/*
 * This file is part of LibreCAD, a 2D CAD program.
 * Copyright (C) 2026 LibreCAD.org
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "lc_offsetworkerclient.h"
#include <QCoreApplication>
#include <QDir>
#include <QProcess>
#include <QThread>
#include <algorithm>
#include <limits>
#include <set>
#include <typeinfo>
#include "rs_line.h"
#include "rs_arc.h"
#include "rs_circle.h"
#include "rs_ellipse.h"
#include <QPointer>

namespace {
constexpr qsizetype Chunk = 65536, DiagnosticCap = 65536;
bool matchesInputs(const LC_OffsetWorkerResult::Reply& reply, const LC_OffsetWorkerRequest::Request& request) {
    namespace Req = LC_OffsetWorkerRequest;
    const auto* result = std::get_if<LC_OffsetWorkerResult::Native>(&reply.result);
    if (result && request.operation.index() == 4) return !result->curve;
    if (!result || !result->curve) return true;
    if (request.operation.index() > 1) return false;
    const auto& curve = *result->curve;
    auto definition = request.operation.index() == 0 ? std::get<Req::Generate>(request.operation).definition :
        std::get<Req::ValidateCache>(request.operation).definition;
    if (!LC_EllipseOffsetGeometry::normaliseBasis(definition.basis) ||
        Req::Values::encodeDefinition(curve.definition) != Req::Values::encodeDefinition(definition)) return false;
    if (request.operation.index() == 1) {
        const auto& raw = std::get<Req::ValidateCache>(request.operation);
        return curve.worldTolerance == raw.worldTolerance &&
            Req::Values::encodeCache(curve.cache) == Req::Values::encodeCache(raw.cache);
    }
    const RS_Ellipse source{nullptr, definition.basis};
    return curve.worldTolerance == LC_CurveOffset::toleranceFor(source, definition.distance, definition.relTolerance);
}
}

struct LC_OffsetTrimWorker::Work {
    std::unique_ptr<Prepared> prepared;
    LC_OffsetWorkerClient::Mode mode;
    Callback callback;
    QElapsedTimer elapsed;
    std::optional<LC_OffsetWorkerClient::Status> clientStatus;
    QByteArray diagnostics;
    unsigned requestsSubmitted = 0, outcomesReceived = 0;
    qint64 generation, revision, epoch, limit;
};

namespace {
bool detachTrimGeometry(RS_Entity& root) {
    if (root.getParent()) return false;
    std::vector<RS_Entity*> nodes{&root}; std::set<RS_Entity*> seen;
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        auto* entity = nodes[i];
        if (!entity || !seen.insert(entity).second || nodes.size() > 16384) return false;
        if (i == 0 && typeid(*entity) != typeid(RS_Line) && typeid(*entity) != typeid(RS_Arc) &&
            typeid(*entity) != typeid(RS_Circle) && typeid(*entity) != typeid(RS_Ellipse) &&
            typeid(*entity) != typeid(RS_Spline) && typeid(*entity) != typeid(LC_OffsetCurve)) return false;
        if (i && typeid(*entity) != typeid(RS_Line)) return false;
        auto* container = dynamic_cast<RS_EntityContainer*>(entity);
        if (container) {
            if (!container->isOwner() || container->size() > 16384 - nodes.size()) return false;
            for (auto* child : *container) {
                if (!child || child->getParent() != container) return false;
                nodes.push_back(child);
            }
        }
    }
    for (auto* entity : nodes) entity->RS_Entity::setLayer(nullptr);
    return true;
}
}

LC_OffsetTrimWorker::LC_OffsetTrimWorker(QObject* parent) : QObject(parent) {
    m_client.setParent(this); m_deadline.setParent(this);
    m_deadline.setSingleShot(true); m_deadline.setTimerType(Qt::PreciseTimer);
    connect(&m_deadline, &QTimer::timeout, this, [this] {
        const auto work = m_work;
        if (work) { m_client.cancel(); finish(work, Status::TimedOut); }
    });
}
LC_OffsetTrimWorker::~LC_OffsetTrimWorker() { cancel(); }
bool LC_OffsetTrimWorker::busy() const noexcept { return bool(m_work) || m_client.busy(); }
void LC_OffsetTrimWorker::cancel() {
    m_deadline.stop(); m_work.reset(); m_client.cancel();
}

bool LC_OffsetTrimWorker::start(std::unique_ptr<RS_Entity> target, RS_Vector targetPick,
    std::unique_ptr<RS_Entity> cutter, RS_Vector cutterPick, bool both,
    const LC_OffsetCacheTrim::Limits& limits, qint64 revision, qint64 epoch,
    LC_OffsetWorkerClient::Mode mode, Callback callback) {
    if (!QCoreApplication::instance() || QThread::currentThread() != thread() ||
        m_work || !target || !cutter || !callback || revision < 0 || epoch < 0 ||
        m_generation == std::numeric_limits<qint64>::max() ||
        m_requestId >= std::numeric_limits<qint64>::max() - 1) return false;
    try {
        QElapsedTimer elapsed; elapsed.start();
        if (!detachTrimGeometry(*target) || !detachTrimGeometry(*cutter)) return false;
        auto work = std::make_shared<Work>(); work->prepared = std::make_unique<Prepared>();
        work->prepared->m_target = std::move(target); work->prepared->m_cutter = std::move(cutter);
        work->prepared->m_sequence = std::make_unique<LC_StoredCacheTrimPreparation>(
            *work->prepared->m_target, targetPick, *work->prepared->m_cutter, cutterPick, both, limits);
        work->mode = mode; work->callback = std::move(callback); work->generation = ++m_generation;
        work->revision = revision; work->epoch = epoch;
        work->limit = mode == LC_OffsetWorkerClient::Mode::Preview ? m_previewLimit : m_commitLimit;
        if (work->limit <= 0 || work->limit > std::numeric_limits<int>::max()) return false;
        work->elapsed = elapsed; m_work = work;
        m_deadline.start(int(std::max<qint64>(1, work->limit - work->elapsed.elapsed())));
        QPointer<LC_OffsetTrimWorker> alive(this);
        QTimer::singleShot(0, this, [alive, work] { if (alive) alive->advance(work); });
        return true;
    } catch (...) { m_deadline.stop(); m_work.reset(); return false; }
}

void LC_OffsetTrimWorker::advance(const std::shared_ptr<Work>& work) {
    if (m_work != work) return;
    if (work->elapsed.elapsed() >= work->limit) { m_client.cancel(); finish(work, Status::TimedOut); return; }
    try {
        if (m_requestId == std::numeric_limits<qint64>::max()) { finish(work, Status::InvalidInput); return; }
        auto request = work->prepared->m_sequence->request({++m_requestId, work->generation, work->revision, work->epoch});
        if (!request) { finish(work, Status::InvalidInput); return; }
        if (work->elapsed.elapsed() >= work->limit) { finish(work, Status::TimedOut); return; }
        QPointer<LC_OffsetTrimWorker> alive(this);
        if (!m_client.submit(*request, work->mode, [alive, work](LC_OffsetWorkerClient::Outcome result) {
            if (!alive || alive->m_work != work) return;
            ++work->outcomesReceived;
            work->clientStatus = result.status; work->diagnostics = std::move(result.diagnostics);
            if (work->elapsed.elapsed() >= work->limit) { alive->finish(work, Status::TimedOut); return; }
            try {
                if (result.status != LC_OffsetWorkerClient::Status::Completed || !result.reaped ||
                    !result.exactGeometryWorkKnown || !result.completed ||
                    !work->prepared->m_sequence->accept(std::move(result.completed))) {
                    alive->finish(work, result.status == LC_OffsetWorkerClient::Status::TimedOut ? Status::TimedOut : Status::WorkerFailed);
                    return;
                }
                if (work->prepared->m_sequence->ready()) alive->finish(work, Status::Completed);
                else QTimer::singleShot(0, alive.data(), [alive, work] { if (alive) alive->advance(work); });
            } catch (...) { if (alive) alive->finish(work, Status::AllocationFailed); }
        })) finish(work, Status::WorkerFailed);
        else ++work->requestsSubmitted;
    } catch (...) { finish(work, Status::AllocationFailed); }
}

void LC_OffsetTrimWorker::finish(const std::shared_ptr<Work>& work, Status status) {
    if (m_work != work) return;
    m_deadline.stop(); m_work.reset();
    auto callback = std::move(work->callback);
    Outcome result; result.status = status; result.clientStatus = work->clientStatus;
    result.requestsSubmitted = work->requestsSubmitted;
    result.outcomesReceived = work->outcomesReceived;
    result.elapsedMilliseconds = work->elapsed.elapsed();
    result.diagnostics = std::move(work->diagnostics);
    if (status == Status::Completed) result.prepared = std::move(work->prepared);
    try { callback(std::move(result)); } catch (...) {}
}
namespace {
void quarantine(std::unique_ptr<QProcess>& process) {
    // An OS that has not reaped after kill must not block the GUI destructor.
    // Retain only the process notifier, with no client/document/callback links.
    auto* retained = process.release();
    // A delayed event turn may jump straight past both deadlines, without
    // observing the earlier kill boundary. Still request kill before detaching.
    if (retained->state() != QProcess::NotRunning) retained->kill();
    QObject::disconnect(retained, nullptr, nullptr, nullptr);
    QObject::connect(retained, &QProcess::finished, retained, &QObject::deleteLater);
    if (retained->state() == QProcess::NotRunning) retained->deleteLater();
}
}

struct LC_OffsetWorkerClient::Job {
    std::vector<LC_OffsetWorkerRequest::Request> requests;
    qint64 limit = 0;
    Callback callback;
    bool batch = false;
    QByteArray frame, diagnostics;
    LC_OffsetWorkerWire::Sequence replies{};
    qsizetype sent = 0;
    qint64 processId = 0;
    bool started = false, inputClosed = false;
    std::optional<Status> stopping;
};

LC_OffsetWorkerClient::LC_OffsetWorkerClient(QObject* parent) : QObject(parent) {
    m_clock.start();
    m_timer.setParent(this);
    m_timer.setInterval(5);
    m_timer.setTimerType(Qt::PreciseTimer);
    connect(&m_timer, &QTimer::timeout, this, &LC_OffsetWorkerClient::tick);
}

LC_OffsetWorkerClient::~LC_OffsetWorkerClient() {
    m_timer.stop();
    if (m_process) {
        disconnect(m_process.get(), nullptr, this, nullptr);
        if (m_process->state() != QProcess::NotRunning) {
            m_process->kill();
            if (!m_process->waitForFinished(int(Deadlines::reap))) quarantine(m_process);
        }
    }
}

QString LC_OffsetWorkerClient::helperPath() {
    return QDir(QCoreApplication::applicationDirPath()).absoluteFilePath(
#ifdef Q_OS_WIN
        QStringLiteral("LibreCADOffsetWorker.exe")
#else
        QStringLiteral("LibreCADOffsetWorker")
#endif
    );
}

bool LC_OffsetWorkerClient::busy() const noexcept { return bool(m_active) || bool(m_queued); }
bool LC_OffsetWorkerClient::healthyAndIdle() const noexcept { return !busy() && !m_poisoned; }

QByteArray LC_OffsetWorkerClient::diagnosticPrefix() const {
    return m_active ? m_active->diagnostics : QByteArray{};
}

qint64 LC_OffsetWorkerClient::now() const noexcept {
    try { return m_testClock ? m_testClock() : m_clock.elapsed(); }
    catch (...) { return -1; }
}

qint64 LC_OffsetWorkerClient::elapsedSince(qint64 origin) const noexcept {
    const auto current = now();
    if (origin < 0 || current < origin) return std::numeric_limits<qint64>::max();
    return current - origin;
}

bool LC_OffsetWorkerClient::submit(const LC_OffsetWorkerRequest::Request& request, Mode mode, Callback callback) {
    try { return enqueue({request}, mode, std::move(callback), false); } catch (...) { return false; }
}

bool LC_OffsetWorkerClient::submitBatch(const std::vector<LC_OffsetWorkerRequest::Request>& requests, Mode mode,
                                        Callback callback) {
    return enqueue(requests, mode, std::move(callback), true);
}

std::unique_ptr<LC_OffsetWorkerClient::Job> LC_OffsetWorkerClient::admit(
    const std::vector<LC_OffsetWorkerRequest::Request>& requests, Mode mode, bool batch) {
    if (!QCoreApplication::instance() || QThread::currentThread() != thread() || m_poisoned ||
        (mode != Mode::Preview && mode != Mode::Commit) ||
        m_deliveryGeneration == std::numeric_limits<std::uint64_t>::max() ||
        requests.empty() || requests.size() > LC_OffsetWorkerWire::MaximumBatchFrames) return {};
    qint64 last = m_lastRequestId;
    for (const auto& request : requests) {
        if (request.token.requestId <= last || !LC_OffsetWorkerRequest::admitted(request)) return {};
        last = request.token.requestId;
    }
    try {
        auto job = std::make_unique<Job>();
        job->requests = requests; job->batch = batch;
        job->limit = mode == Mode::Preview ? m_previewLimit : m_commitLimit;
        job->replies = LC_OffsetWorkerWire::Sequence(requests.size()); // More replies than requests refuse at once.
        for (const auto& request : requests) {
            const auto fields = LC_OffsetWorkerRequest::encode(request);
            if (!fields) return {};
            const auto frame = LC_OffsetWorkerWire::encode(*fields);
            if (frame.isEmpty() || frame.size() > LC_OffsetWorkerWire::MaximumBatchBytes - job->frame.size()) return {};
            job->frame.append(frame);
        }
        m_lastRequestId = last;
        return job;
    } catch (...) { return {}; }
}

bool LC_OffsetWorkerClient::enqueue(const std::vector<LC_OffsetWorkerRequest::Request>& requests, Mode mode,
                                    Callback callback, bool batch) {
    if (!callback) return false;
    auto job = admit(requests, mode, batch);
    if (!job) return false;
    job->callback = std::move(callback);
    ++m_deliveryGeneration;
    if (m_queued) {
        auto old = std::move(m_queued);
        Outcome outcome; outcome.status = Status::Superseded;
        deliver(std::move(old->callback), std::move(outcome));
    }
    m_queued = std::move(job);
    if (m_active) stop(Status::Superseded);
    else start();
    return true;
}

void LC_OffsetWorkerClient::cancel() {
    Q_ASSERT(QThread::currentThread() == thread());
    m_cancelledThrough = m_lastRequestId;
    if (m_queued) {
        auto old = std::move(m_queued);
        Outcome outcome; outcome.status = Status::Cancelled;
        deliver(std::move(old->callback), std::move(outcome));
    }
    if (m_active) stop(Status::Cancelled);
}

void LC_OffsetWorkerClient::start() {
    if (!m_queued || m_active || m_poisoned) return;
    m_active = std::move(m_queued);
    m_startedAt = now(); m_stoppedAt = 0;
    try {
        m_process = std::make_unique<QProcess>();
        m_process->setProcessChannelMode(QProcess::SeparateChannels);
        connect(m_process.get(), &QProcess::started, this, [this] {
            if (!m_active) return;
            try {
                auto hook = std::move(m_testStarted);
                m_testStarted = {};
                if (hook) hook(*m_process);
            } catch (...) { stop(Status::AllocationFailed); return; }
            if (!m_active || !m_process) return;
            m_active->started = true;
            m_active->processId = m_process->processId();
            if (m_active->stopping) m_process->terminate();
            else pump();
        });
        connect(m_process.get(), &QProcess::bytesWritten, this, [this] { pump(); });
        connect(m_process.get(), &QProcess::readyReadStandardOutput, this, [this] { drain(); });
        connect(m_process.get(), &QProcess::readyReadStandardError, this, [this] { drain(); });
        // Finalization is polled, not performed inside QProcess's signal stack.
        m_process->setProgram(helperPath());
        m_process->setArguments(m_active->batch
            ? QStringList{QStringLiteral("--protocol=8"), QStringLiteral("--batch")}
            : QStringList{QStringLiteral("--protocol=8")});
        m_process->start();
        m_timer.start();
    } catch (...) {
        if (m_process && m_process->state() != QProcess::NotRunning) stop(Status::AllocationFailed);
        else { m_active->stopping = Status::AllocationFailed; finish(true); }
    }
}

void LC_OffsetWorkerClient::pump() {
    if (!m_active || m_active->stopping || !m_active->started || m_active->inputClosed) return;
    auto& job = *m_active;
    while (job.sent < job.frame.size() && m_process->bytesToWrite() < Chunk) {
        const auto n = m_process->write(job.frame.constData() + job.sent,
            std::min(Chunk, job.frame.size() - job.sent));
        if (n <= 0) { stop(Status::ProcessFailed); return; }
        job.sent += n;
    }
    if (job.sent == job.frame.size()) { job.inputClosed = true; m_process->closeWriteChannel(); }
}

std::optional<LC_OffsetWorkerClient::Status> LC_OffsetWorkerClient::readInto(Job& job, QProcess& process) {
    try {
        for (const auto channel : {QProcess::StandardOutput, QProcess::StandardError}) {
            process.setReadChannel(channel);
            while (process.bytesAvailable() > 0) {
                auto bytes = process.read(Chunk);
                if (bytes.isEmpty()) break;
                if (channel == QProcess::StandardOutput) {
                    if (!job.replies.append(bytes)) return Status::ProtocolFailed;
                } else {
                    if (bytes.size() > DiagnosticCap - job.diagnostics.size()) return Status::ProtocolFailed;
                    job.diagnostics.append(bytes);
                }
            }
        }
        process.setReadChannel(QProcess::StandardOutput);
    } catch (...) { return Status::AllocationFailed; }
    return std::nullopt;
}

void LC_OffsetWorkerClient::drain() {
    if (!m_active || m_active->stopping || !m_process) return;
    if (const auto failure = readInto(*m_active, *m_process)) stop(*failure);
}

void LC_OffsetWorkerClient::stop(Status status) {
    if (!m_active || m_active->stopping) return;
    m_active->stopping = status;
    m_stoppedAt = now();
    // Before started(), a forked child may still carry the parent's signal
    // handlers and open report files. Wait for exec confirmation before SIGTERM;
    // the fixed kill deadline still bounds a child stuck in Starting.
    if (m_process && m_active->started && m_process->state() == QProcess::Running) m_process->terminate();
    m_timer.start();
}

void LC_OffsetWorkerClient::tick() {
    if (!m_active) { m_timer.stop(); return; }
    if (!m_active->stopping && ((!m_active->started && Deadlines::expired(elapsedSince(m_startedAt), m_startupLimit)) ||
        Deadlines::expired(elapsedSince(m_startedAt), m_active->limit)))
        stop(Status::TimedOut);
    if (!m_process || m_process->state() == QProcess::NotRunning) { finish(true); return; }
    if (m_active->stopping) {
        if (Deadlines::expired(elapsedSince(m_stoppedAt), Deadlines::terminate + Deadlines::reap)) {
            m_poisoned = true; quarantine(m_process); finish(false);
        } else if (Deadlines::expired(elapsedSince(m_stoppedAt), Deadlines::terminate)) m_process->kill();
    }
}

LC_OffsetWorkerClient::Outcome LC_OffsetWorkerClient::conclude(Job& job, const QProcess* process, bool reaped,
                                                              qint64 startedAt) const {
    Outcome outcome;
    QByteArray replyFailureDiagnostic;
    outcome.reaped = reaped;
    outcome.elapsedMilliseconds = elapsedSince(startedAt);
    try {
        if (!reaped) outcome.status = Status::ReapFailed;
        else if (job.stopping) outcome.status = *job.stopping;
        else if (!process || !job.started) outcome.status = Status::StartFailed;
        else if (!job.inputClosed || process->exitStatus() != QProcess::NormalExit || process->exitCode())
            outcome.status = Status::ProcessFailed;
        else {
            auto& requests = job.requests;
            const auto messages = job.replies.finish();
            std::vector<LC_OffsetWorkerResult::Reply> replies;
            std::optional<LC_OffsetWorkerResult::Failure> failure;
            bool matched = messages.size() == requests.size();
            for (std::size_t i = 0; matched && !failure && i < messages.size(); ++i) {
                auto& work = outcome.transportWork;
                work.payloadBytes += messages[i].work.payloadBytes; work.items += messages[i].work.items;
                work.deepest = std::max(work.deepest, messages[i].work.deepest);
                auto reply = LC_OffsetWorkerResult::decode(messages[i].fields, requests[i]);
                if (!reply || !matchesInputs(*reply, requests[i])) matched = false;
                else if (reply->failure != LC_OffsetWorkerResult::Failure::None) failure = reply->failure;
                else replies.push_back(std::move(*reply));
            }
            outcome.elapsedMilliseconds = elapsedSince(startedAt);
            if (!matched) outcome.status = Status::ProtocolFailed;
            else if (failure) {
                outcome.status = Status::ProcessFailed;
                replyFailureDiagnostic = QByteArrayLiteral("worker-reply-failure=") + QByteArray::number(int(*failure));
            }
            else if (Deadlines::expired(outcome.elapsedMilliseconds, job.limit))
                outcome.status = Status::TimedOut;
            else {
                outcome.batch.reserve(replies.size());
                for (std::size_t i = 0; i < replies.size(); ++i)
                    outcome.batch.emplace_back(new LC_OffsetWorkerCompletion(std::move(requests[i]), std::move(replies[i])));
                if (!job.batch) { outcome.completed = std::move(outcome.batch.front()); outcome.batch.clear(); }
                outcome.status = Status::Completed;
                outcome.exactGeometryWorkKnown = true;
            }
        }
    } catch (...) { outcome.status = Status::AllocationFailed; outcome.completed.reset(); outcome.batch.clear(); }
    outcome.diagnostics = std::move(job.diagnostics);
    const auto appendDiagnostic = [&outcome](const QByteArray& diagnostic) {
        if (diagnostic.isEmpty()) return;
        const qsizetype available = DiagnosticCap - diagnostic.size();
        if (outcome.diagnostics.size() >= available) outcome.diagnostics.truncate(available - 1);
        if (!outcome.diagnostics.isEmpty() && !outcome.diagnostics.endsWith('\n')) outcome.diagnostics.append('\n');
        outcome.diagnostics.append(diagnostic);
    };
    if (!reaped || (outcome.status == Status::ProcessFailed && process)) {
        // Quarantine releases the QProcess. Keep the original stop reason from the job.
        QByteArray processDiagnostic;
        if (!reaped) {
            processDiagnostic = QByteArrayLiteral("worker-reap-failed stop-status=") +
                QByteArray::number(job.stopping ? int(*job.stopping) : -1) +
                QByteArrayLiteral(" elapsed-ms=") + QByteArray::number(outcome.elapsedMilliseconds) +
                QByteArrayLiteral(" request-limit-ms=") + QByteArray::number(job.limit);
        } else {
            processDiagnostic = QByteArrayLiteral("worker-process-state=") +
                QByteArray::number(int(process->state())) + QByteArrayLiteral(" exit-status=") +
                QByteArray::number(int(process->exitStatus())) + QByteArrayLiteral(" exit-code=") +
                QByteArray::number(process->exitCode());
        }
        processDiagnostic += QByteArrayLiteral(" pid=") +
            QByteArray::number(job.processId) + QByteArrayLiteral(" started=") +
            QByteArray::number(job.started) + QByteArrayLiteral(" input-closed=") +
            QByteArray::number(job.inputClosed);
        appendDiagnostic(processDiagnostic);
    }
    appendDiagnostic(replyFailureDiagnostic);
    return outcome;
}

void LC_OffsetWorkerClient::finish(bool reaped) {
    if (!m_active) return;
    if (!m_active->stopping) drain();
    auto outcome = conclude(*m_active, m_process.get(), reaped, m_startedAt);
    auto callback = std::move(m_active->callback);
    m_active.reset(); m_process.reset(); m_timer.stop();
    deliver(std::move(callback), std::move(outcome));
    if (!m_poisoned) start();
    else if (m_queued) {
        auto queued = std::move(m_queued);
        Outcome refused; refused.status = Status::ReapFailed; refused.reaped = false;
        refused.diagnostics = QByteArrayLiteral("worker-not-started=prior-reap-failure");
        deliver(std::move(queued->callback), std::move(refused));
    }
}

LC_OffsetWorkerClient::Outcome LC_OffsetWorkerClient::runBlocking(
    const std::vector<LC_OffsetWorkerRequest::Request>& requests, Mode mode, qint64 within) {
    Outcome outcome; outcome.status = Status::StartFailed;
    if (busy()) return outcome;
    const qint64 startedAt = now();
    auto job = admit(requests, mode, true);
    if (!job) return outcome;
    // Only this process's own pipes are waited on: no timer, queued call or
    // deferred delete of the caller runs before this returns.
    if (within >= 0) job->limit = std::min(job->limit, within);
    if (Deadlines::expired(elapsedSince(startedAt), job->limit)) {
        job->stopping = Status::TimedOut;
        return conclude(*job, nullptr, true, startedAt);
    }
    const auto left = [&](qint64 bound) {
        const auto elapsed = elapsedSince(startedAt);
        return int(std::clamp<qint64>(std::min(bound, job->limit - elapsed), 0, std::numeric_limits<int>::max()));
    };
    auto process = std::make_unique<QProcess>();
    try {
        process->setProcessChannelMode(QProcess::SeparateChannels);
        process->setProgram(helperPath());
        process->setArguments({QStringLiteral("--protocol=8"), QStringLiteral("--batch")});
        process->start();
        if (process->waitForStarted(left(m_startupLimit))) {
            job->started = true; job->processId = process->processId();
            if (auto hook = std::exchange(m_testStarted, {})) hook(*process);
        }
        if (Deadlines::expired(elapsedSince(startedAt), job->limit)) job->stopping = Status::TimedOut;
        if (!job->stopping && job->started && process->state() == QProcess::Running) {
            if (process->write(job->frame) != job->frame.size()) job->stopping = Status::ProcessFailed;
            job->sent = job->frame.size(); job->inputClosed = true; process->closeWriteChannel();
        }
        while (!job->stopping && job->started && process->state() != QProcess::NotRunning) {
            if (Deadlines::expired(elapsedSince(startedAt), job->limit)) { job->stopping = Status::TimedOut; break; }
            process->waitForFinished(left(10));
            if (const auto failure = readInto(*job, *process)) job->stopping = failure;
        }
        if (!job->stopping && job->started) {
            if (const auto failure = readInto(*job, *process)) job->stopping = failure;
        }
    } catch (...) { if (!job->stopping) job->stopping = Status::AllocationFailed; }
    bool reaped = process->state() == QProcess::NotRunning;
    if (!reaped) {
        process->terminate();
        if (!process->waitForFinished(int(Deadlines::terminate))) process->kill();
        reaped = process->state() == QProcess::NotRunning || process->waitForFinished(int(Deadlines::reap));
        if (!reaped) { m_poisoned = true; quarantine(process); }
    }
    outcome = conclude(*job, process.get(), reaped, startedAt);
    if (m_poisoned) { outcome.completed.reset(); outcome.batch.clear(); outcome.exactGeometryWorkKnown = false; }
    return outcome;
}

void LC_OffsetWorkerClient::deliver(Callback callback, Outcome outcome) {
    // Deferred delivery avoids reentrancy while replacing a queued job. Owner
    // destruction drops the functor before it can reach a document callback.
    const auto generation = m_deliveryGeneration;
    QTimer::singleShot(0, this, [this, generation, callback = std::move(callback), outcome = std::move(outcome)]() mutable {
        // A batch carries increasing IDs: its last one decides cancellation.
        const auto* last = outcome.completed ? outcome.completed.get() :
            outcome.batch.empty() ? nullptr : outcome.batch.back().get();
        if (outcome.status == Status::Completed && last &&
            (m_poisoned || generation != m_deliveryGeneration ||
             last->request().token.requestId <= m_cancelledThrough)) {
            outcome.status = last->request().token.requestId <= m_cancelledThrough ?
                Status::Cancelled : Status::Superseded;
            outcome.completed.reset();
            outcome.batch.clear();
            outcome.exactGeometryWorkKnown = false;
        }
        callback(std::move(outcome));
    });
}
