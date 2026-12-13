/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
#include "lc_offsetimportsession.h"

#include "rs_filterdxfrw.h"
#include "rs_fileio.h"
#include "rs_block.h"
#include <QByteArray>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QPointer>
#include <QThread>
#include <algorithm>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

namespace {
bool addAllocation(std::size_t &total, std::size_t count, std::size_t width) {
    if (count > (std::numeric_limits<std::size_t>::max() - total) / width) return false;
    total += count * width;
    return true;
}

template <typename T>
bool addVectorAllocation(std::size_t &total, const std::vector<T> &items) {
    return addAllocation(total, items.capacity(), sizeof(T));
}

std::optional<std::size_t> sourceAllocation(const LC_OffsetSourceDefinition &definition) {
    if (!definition.isWellFormed()) return std::nullopt;
    std::size_t total = sizeof(LC_OffsetSourceDefinition);
    const bool sized = std::visit([&](const auto &source) {
        using T = std::decay_t<decltype(source)>;
        if constexpr (std::is_same_v<T, RS_SplineData>) {
            return addAllocation(total, 1, sizeof(T)) &&
                addVectorAllocation(total, source.controlPoints) &&
                addVectorAllocation(total, source.knotslist) &&
                addVectorAllocation(total, source.weights) &&
                addVectorAllocation(total, source.fitPoints) &&
                addVectorAllocation(total, source.savedOpenKnots);
        } else if constexpr (std::is_same_v<T, LC_SplinePointsData>) {
            return addAllocation(total, 1, sizeof(T)) &&
                addVectorAllocation(total, source.splinePoints) &&
                addVectorAllocation(total, source.controlPoints);
        } else if constexpr (std::is_same_v<T, LC_OffsetPolylineData>) {
            return addAllocation(total, 1, sizeof(T)) &&
                addVectorAllocation(total, source.segments);
        } else {
            return addAllocation(total, 1, sizeof(T));
        }
    }, definition.source.value);
    return sized ? std::optional<std::size_t>(total) : std::nullopt;
}
}

void LC_OffsetImportBudget::report(LC_OffsetImportDiagnostic::Kind kind, int reason, std::size_t item, int detail) {
    if (diagnostics.size() == 32) { ++suppressedDiagnostics; return; }
    diagnostics.push_back({kind, reason, detail, item});
}

bool LC_OffsetImportBudget::admit(const RS_SplineData& cache, const LC_OffsetCurveXData::Definition& definition,
                                  std::size_t metadataItems,
                                  const LC_OffsetCurveXData::XData* fallbackXData) {
    std::size_t size = sizeof(LC_OffsetImportPlaceholder::Carrier);
    const auto add = [&](std::size_t count, std::size_t width) {
        if (count > (MaximumBytes - size) / width) return false;
        size += count * width; return true;
    };
    if (carriers >= MaximumCarriers ||
        !add(cache.controlPoints.size(), sizeof(RS_Vector)) || !add(cache.fitPoints.size(), sizeof(RS_Vector)) ||
        !add(cache.knotslist.size(), sizeof(double)) || !add(cache.weights.size(), sizeof(double)) ||
        !add(cache.savedOpenKnots.size(), sizeof(double)) ||
        !add(metadataItems, sizeof(std::shared_ptr<DRW_Variant>)) ||
        !add(definition.tail.size(), sizeof(LC_OffsetCurveExtension))) { ++refused; report(LC_OffsetImportDiagnostic::Kind::Budget); return false; }
    if (definition.source) {
        const auto allocation = sourceAllocation(*definition.source);
        if (!allocation || !add(*allocation, 1)) {
            ++refused; report(LC_OffsetImportDiagnostic::Kind::Budget); return false;
        }
    }
    if (fallbackXData) {
        if (!add(fallbackXData->size(), sizeof(std::shared_ptr<DRW_Variant>))) {
            ++refused; report(LC_OffsetImportDiagnostic::Kind::Budget); return false;
        }
        for (const auto& item : *fallbackXData) {
            if (!item) continue;
            const std::size_t payload = item->type() == DRW_Variant::STRING && item->content.s
                ? item->content.s->size()
                : item->type() == DRW_Variant::BINARY ? item->binary()->size() : 0;
            if (!add(payload, 1)) {
                ++refused; report(LC_OffsetImportDiagnostic::Kind::Budget); return false;
            }
        }
    }
    for (const auto& item : definition.tail) if (const auto* text = std::get_if<QString>(&item.value))
        if (!add(std::size_t(text->size()), sizeof(QChar))) { ++refused; report(LC_OffsetImportDiagnostic::Kind::Budget); return false; }
    if (size > (MaximumBytes - bytes) / 3) { ++refused; report(LC_OffsetImportDiagnostic::Kind::Budget); return false; }
    ++carriers; bytes += size * 3; return true;
}

namespace {
struct ImportCandidate { RS_EntityContainer* parent; LC_OffsetImportPlaceholder* entity; unsigned long long id; };
}

struct LC_OffsetImportSession::Work {
    struct XrefSnapshot {
        QString path;
        LC_OffsetImportSourceStamp stamp;
        QByteArray bytes;
    };
    QString file, error;
    RS2::FormatType type = RS2::FormatUnknown;
    RS2::DxfTextEncoding encoding = RS2::DxfTextEncoding::Declared;
    bool partial = false, expired = false, awaitingDecision = false, direct = false;
    qint64 generation = 0;
    std::size_t index = 0, admitted = 0, downgraded = 0;
    // Candidates before this index go one per helper, after their batch failed.
    std::size_t singleUntil = 0;
    std::optional<Status> terminal;
    Callback callback;
    PartialRequest partialRequest;
    std::unique_ptr<RS_Graphic> ownedGraphic;
    RS_Graphic* graphic = nullptr;
    std::shared_ptr<LC_OffsetImportBudget> budget;
    LC_OffsetImportSourceStamp sourceStamp;
    QFile source;
    QByteArray snapshot;
    qint64 expectedSize = -1;
    qint64 xrefBytes = 0;
    std::map<QString, XrefSnapshot> xrefSnapshots;
    std::optional<Status> xrefFailure;
    QString xrefError;
    std::vector<ImportCandidate> candidates;
};

namespace {
// Largest file held in memory for a byte-exact parse; bigger ones are read from the open file.
constexpr qint64 ImportSnapshotLimit = qint64{256} * 1024 * 1024;
constexpr qint64 ImportSnapshotChunk = qint64{256} * 1024;
constexpr std::size_t ImportXrefCountLimit = 64;
// Carriers one helper process validates together: one process start per batch, not per carrier.
constexpr std::size_t ImportBatchSize = 32;
static_assert(ImportBatchSize <= LC_OffsetWorkerWire::MaximumBatchFrames);

bool supportedImportType(RS2::FormatType type) {
    switch (type) {
    case RS2::FormatDXFRW: case RS2::FormatDXFRW12: case RS2::FormatDXFRW14:
    case RS2::FormatDXFRW2000: case RS2::FormatDXFRW2004: case RS2::FormatDXFRW2010:
    case RS2::FormatDXFRW2013: case RS2::FormatDXFRW2018:
#ifdef DWGSUPPORT
    case RS2::FormatDWG: case RS2::FormatDWG2004: case RS2::FormatDWG2007:
    case RS2::FormatDWG2010: case RS2::FormatDWG2013: case RS2::FormatDWG2018:
#endif
        return true;
    default: return false;
    }
}

// One pass over the drawing, whatever its size; only placeholders are remembered. The first
// MaximumCarriers become candidates and the rest are downgraded by finish().
bool collectCandidates(RS_Graphic& graphic, std::vector<ImportCandidate>& result) {
    std::set<const RS_Entity*> seen;
    const auto scan = [&](RS_EntityContainer& parent) {
        if (!parent.isOwner()) return false;
        for (auto* entity : parent) {
            if (!entity || entity->getParent() != &parent) return false;
            auto* marker = dynamic_cast<LC_OffsetImportPlaceholder*>(entity);
            if (!marker || result.size() == LC_OffsetImportBudget::MaximumCarriers) continue;
            if (!seen.insert(entity).second) return false;
            result.push_back({&parent, marker, marker->getId()});
        }
        return true;
    };
    if (!scan(graphic)) return false;
    for (unsigned i = 0; i < graphic.countBlocks(); ++i) {
        auto* block = graphic.blockAt(i);
        if (block && !scan(*block)) return false;
    }
    return true;
}

bool candidateLive(RS_Graphic& graphic, const ImportCandidate& candidate) {
    bool parentLive = candidate.parent == &graphic;
    if (!parentLive) for (unsigned i = 0; i < graphic.countBlocks(); ++i)
        if (graphic.blockAt(i) == candidate.parent) { parentLive = true; break; }
    if (!parentLive || !candidate.parent->isOwner() || candidate.parent->findEntityIndex(candidate.entity) < 0) return false;
    return candidate.entity->getParent() == candidate.parent && candidate.entity->getId() == candidate.id;
}

// Walks every owning container once; leaves are tested in place, so memory follows the nesting
// of the drawing, not its entity count.
bool containsPlaceholder(RS_Graphic& graphic) {
    std::vector<const RS_EntityContainer*> pending{&graphic};
    for (unsigned i = 0; i < graphic.countBlocks(); ++i) if (const auto* block = graphic.blockAt(i)) pending.push_back(block);
    std::set<const RS_EntityContainer*> seen;
    while (!pending.empty()) {
        const auto* container = pending.back();
        pending.pop_back();
        if (!seen.insert(container).second || (container != &graphic && !container->isOwner())) continue;
        for (const auto* child : *container) {
            if (!child) continue;
            if (dynamic_cast<const LC_OffsetImportPlaceholder*>(child)) return true;
            if (const auto* nested = dynamic_cast<const RS_EntityContainer*>(child)) pending.push_back(nested);
        }
    }
    return false;
}

// The parser admits every placeholder through the budget (clones of admitted ones included), so
// a drawing the session parsed itself with none admitted has nothing to scan for. A graphic
// the caller supplied is always scanned.
bool hasCarriers(bool parsedHere, const LC_OffsetImportBudget& budget) {
    return !parsedHere || budget.carriers != 0;
}

std::unique_ptr<RS_Spline> fallbackSpline(const LC_OffsetImportPlaceholder& placeholder) {
    auto spline = std::make_unique<RS_Spline>(placeholder);
    const auto& xdata = placeholder.carrier().fallbackXData;
    if (!xdata.empty()) spline->setDrwExtData(xdata);
    return spline;
}

std::size_t downgradePlaceholders(RS_Graphic& graphic) noexcept {
    std::size_t downgraded = 0;
    const auto downgrade = [&downgraded](RS_EntityContainer& parent) {
        for (unsigned index = 0; index < parent.count(); ++index) {
            auto* placeholder = dynamic_cast<LC_OffsetImportPlaceholder*>(parent.entityAt(int(index)));
            if (!placeholder) continue;
            try {
                auto fallback = fallbackSpline(*placeholder);
                fallback->setParent(&parent);
                parent.insertEntity(int(index), fallback.get());
                if (parent.removeEntity(placeholder)) {
                    fallback.release();
                    ++downgraded;
                } else {
                    parent.removeEntity(fallback.get());
                }
            } catch (...) {
                // Its RS_Spline base remains renderable if fallback allocation fails.
            }
        }
    };
    downgrade(graphic);
    for (unsigned i = 0; i < graphic.countBlocks(); ++i)
        if (auto* block = graphic.blockAt(i)) downgrade(*block);
    return downgraded;
}
}

LC_OffsetImportSession::LC_OffsetImportSession(QObject* parent) : QObject(parent) {
    m_worker.setParent(this); m_deadline.setParent(this); m_deadline.setSingleShot(true);
    connect(&m_deadline, &QTimer::timeout, this, [this] {
        const auto work = m_work; if (!work) return;
        try { work->budget->report(LC_OffsetImportDiagnostic::Kind::Timeout, 0, work->index); }
        catch (...) { finish(work, Status::ResourceLimit); return; }
        work->expired = true; m_worker.cancel(); advance(work);
    });
}
LC_OffsetImportSession::~LC_OffsetImportSession() { cancel(); }
bool LC_OffsetImportSession::supportsType(RS2::FormatType type) { return supportedImportType(type); }
bool LC_OffsetImportSession::busy() const noexcept { return bool(m_work) || m_worker.busy(); }
void LC_OffsetImportSession::cancel() { m_deadline.stop(); m_work.reset(); m_worker.cancel(); }

bool LC_OffsetImportSession::start(const QString& file, RS2::FormatType type,
    RS2::DxfTextEncoding encoding, bool acceptPartial, Callback callback) {
    return start(file, type, encoding, [acceptPartial](bool, const QString&) { return acceptPartial; },
                 std::move(callback));
}

bool LC_OffsetImportSession::start(const QString& file, RS2::FormatType type,
    RS2::DxfTextEncoding encoding, PartialDecision decision, Callback callback) {
    return startWithDecision(file, type, encoding,
        [decision = std::move(decision)](bool hasEntities, const QString& error, PartialReply reply) {
            reply(decision && decision(hasEntities, error));
        }, std::move(callback));
}

bool LC_OffsetImportSession::startWithDecision(const QString& file, RS2::FormatType type,
    RS2::DxfTextEncoding encoding, PartialRequest request, Callback callback) {
    if (!QCoreApplication::instance() || QThread::currentThread() != thread() || busy() || !m_worker.healthyAndIdle() || !callback || file.isEmpty() ||
        m_generation == std::numeric_limits<qint64>::max()) return false;
    const QPointer<LC_OffsetImportSession> alive(this);
    try {
        auto work = std::make_shared<Work>();
        work->file = file; work->type = type; work->encoding = encoding; work->partialRequest = std::move(request);
        work->generation = ++m_generation; work->callback = std::move(callback);
        work->ownedGraphic = std::make_unique<RS_Graphic>();
        work->graphic = work->ownedGraphic.get();
        work->graphic->initForNewDocument();
        if (!alive) return false;
        work->budget = std::make_shared<LC_OffsetImportBudget>(); m_work = work;
        QTimer::singleShot(0, this, [alive, work] { if (alive) alive->parse(work); });
        return true;
    } catch (...) { if (alive) m_work.reset(); return false; }
}

LC_OffsetImportSession::Outcome LC_OffsetImportSession::validateExistingGraphic(
    RS_Graphic& graphic, std::shared_ptr<LC_OffsetImportBudget> budget) {
    Outcome outcome;
    outcome.status = Status::ResourceLimit;
    outcome.error = QStringLiteral("Offset import could not start bounded worker validation");
    if (!QCoreApplication::instance()) {
        outcome.downgraded = downgradePlaceholders(graphic);
        return outcome;
    }
    // Callers expect a blocking read: only the helper's own pipes are waited on,
    // so none of their timers, queued calls or deferred deletes run meanwhile.
    LC_OffsetImportSession session;
    auto work = std::make_shared<Work>();
    work->graphic = &graphic;
    work->budget = budget ? std::move(budget) : std::make_shared<LC_OffsetImportBudget>();
    work->generation = ++session.m_generation;
    work->callback = [&outcome](Outcome result) { outcome = std::move(result); };
    session.m_work = work;
    try {
        if (!collectCandidates(graphic, work->candidates)) { session.finish(work, Status::ResourceLimit); return outcome; }
        work->downgraded = work->budget->refused;
        QElapsedTimer elapsed; elapsed.start();
        const auto commit = LC_OffsetWorkerClient::Deadlines::commit;
        while (work->index < work->candidates.size()) {
            if (LC_OffsetWorkerClient::Deadlines::expired(elapsed.elapsed(), commit)) { session.consume(work, {}); continue; }
            const auto count = session.batchSize(*work);
            const auto requests = session.requestsFor(*work, count);
            if (requests.empty()) { session.finish(work, Status::ResourceLimit); return outcome; }
            const auto remaining = commit - elapsed.elapsed();
            if (remaining <= 0) { session.consume(work, {}); continue; }
            session.accept(work, count, session.m_worker.runBlocking(requests,
                LC_OffsetWorkerClient::Mode::Commit, remaining));
        }
        session.finish(work, session.m_worker.healthyAndIdle() ? Status::Complete : Status::ResourceLimit);
    } catch (...) { if (session.m_work == work) session.finish(work, Status::ResourceLimit); }
    if (session.m_work == work) outcome.downgraded = downgradePlaceholders(graphic);
    return outcome;
}

void LC_OffsetImportSession::parse(const std::shared_ptr<Work>& work) {
    if (m_work != work) return;
    const QPointer<LC_OffsetImportSession> alive(this);
    try {
        const auto type = work->type == RS2::FormatUnknown ? RS_FileIO::detectFormat(work->file, false) : work->type;
        if (!supportedImportType(type)) { work->error = tr("Unsupported offset import format"); finish(work, Status::ReadFailed); return; }
        work->type = type;
        work->sourceStamp = LC_OffsetImportSourceStamp::capture(work->file);
#if defined(Q_OS_UNIX) || defined(Q_OS_WIN)
        if (!work->file.startsWith(QLatin1String(":/")) &&
            (!work->sourceStamp.valid || !work->sourceStamp.native.valid)) {
            work->error = tr("The source file identity could not be verified.");
            finish(work, Status::ReadFailed); return;
        }
#endif
        if (m_testBeforeSourceOpen) {
            auto hook = std::move(m_testBeforeSourceOpen); m_testBeforeSourceOpen = {}; hook();
            if (!alive || m_work != work) return;
        }
        work->source.setFileName(work->file);
        if (!work->source.open(QIODevice::ReadOnly) || work->source.isSequential()) {
            work->error = tr("The source file could not be opened for a bounded import.");
            finish(work, Status::ReadFailed); return;
        }
#if defined(Q_OS_UNIX) || defined(Q_OS_WIN)
        if (work->sourceStamp.native.valid && !work->sourceStamp.matchesDescriptor(work->source.handle())) {
            work->error = tr("The source file changed while it was being opened; the drawing was not opened.");
            finish(work, Status::SourceChanged); return;
        }
#endif
        work->expectedSize = work->source.size();
        if (work->expectedSize < 0) {
            work->error = tr("The source file size could not be verified.");
            finish(work, Status::ReadFailed); return;
        }
        if (work->expectedSize > ImportSnapshotLimit) {
            // Stream the verified open file. Reopening the path could read a different drawing.
            work->direct = true;
            QTimer::singleShot(0, this, [alive, work] { if (alive) alive->parseSnapshot(work); });
            return;
        }
        QTimer::singleShot(0, this, [alive, work] { if (alive) alive->captureSource(work); });
    } catch (...) { if (alive && m_work == work) finish(work, Status::ResourceLimit); }
}

void LC_OffsetImportSession::captureSource(const std::shared_ptr<Work>& work) {
    if (m_work != work) return;
    const QPointer<LC_OffsetImportSession> alive(this);
    try {
        const QByteArray chunk = work->source.read(ImportSnapshotChunk);
        if (work->source.error() != QFileDevice::NoError || (chunk.isEmpty() && !work->source.atEnd())) {
            work->error = tr("The source file could not be read completely.");
            finish(work, Status::ReadFailed); return;
        }
        if (chunk.size() > ImportSnapshotLimit - work->snapshot.size()) {
            work->error = tr("The source file exceeds the 256 MiB staged import size limit.");
            finish(work, Status::ResourceLimit); return;
        }
        work->snapshot.append(chunk);
        if (m_testAfterSnapshotChunk) {
            auto hook = std::move(m_testAfterSnapshotChunk); m_testAfterSnapshotChunk = {}; hook();
            if (!alive || m_work != work) return;
        }
        if (!work->source.atEnd()) {
            QTimer::singleShot(0, this, [alive, work] { if (alive) alive->captureSource(work); });
            return;
        }
        if (work->snapshot.size() != work->expectedSize ||
            (work->sourceStamp.valid && !work->sourceStamp.matches(work->file))
#if defined(Q_OS_UNIX) || defined(Q_OS_WIN)
            || (work->sourceStamp.native.valid && !work->sourceStamp.matchesDescriptor(work->source.handle()))
#endif
        ) {
            work->error = tr("The source file changed while it was being read; the drawing was not opened.");
            finish(work, Status::SourceChanged); return;
        }
        parseSnapshot(work);
    } catch (...) { if (alive && m_work == work) finish(work, Status::ResourceLimit); }
}

void LC_OffsetImportSession::parseSnapshot(const std::shared_ptr<Work>& work) {
    if (m_work != work) return;
    const QPointer<LC_OffsetImportSession> alive(this);
    try {
        RS_FilterDXFRW filter; filter.m_deferOffsetAdmission = true; filter.m_offsetImportBudget = work->budget;
        filter.setDxfTextEncoding(work->encoding);
        filter.m_xrefSnapshotProvider = [alive, work](const QString& path, QByteArray& bytes) {
            return alive && alive->snapshotXref(work, path, bytes);
        };
        work->graphic->setFormatType(work->type);
        const bool read = work->direct
            ? filter.fileImportOpenFile(*work->graphic, work->source, work->type)
            : filter.fileImportBytes(*work->graphic, work->file, work->type, work->snapshot);
        work->snapshot = QByteArray{};
        for (auto& entry : work->xrefSnapshots)
            entry.second.bytes = QByteArray{};
        if (!alive || m_work != work) return;
        if (m_testAfterRead) {
            auto hook = std::move(m_testAfterRead); m_testAfterRead = {}; hook();
            if (!alive || m_work != work) return;
        }
        if (m_testAfterSnapshotParse) {
            auto hook = std::move(m_testAfterSnapshotParse); m_testAfterSnapshotParse = {};
            hook(*work->graphic);
            if (!alive || m_work != work) return;
        }
        if ((work->sourceStamp.valid && !work->sourceStamp.matches(work->file))
#if defined(Q_OS_UNIX) || defined(Q_OS_WIN)
            || (work->sourceStamp.native.valid && !work->sourceStamp.matchesDescriptor(work->source.handle()))
#endif
        ) {
            work->error = tr("The source file changed while it was being read; the drawing was not opened.");
            finish(work, Status::SourceChanged); return;
        }
        for (const auto& entry : work->xrefSnapshots) {
            if (!entry.second.stamp.matches(entry.second.path)) {
                work->error = tr("An external reference changed while it was being read; the drawing was not opened.");
                finish(work, Status::SourceChanged); return;
            }
        }
        if (work->xrefFailure) {
            work->error = work->xrefError;
            finish(work, *work->xrefFailure); return;
        }
        if (work->source.error() != QFileDevice::NoError) {
            work->error = tr("The source file could not be read completely.");
            finish(work, Status::ReadFailed); return;
        }
        work->source.close();
        if (!read) { work->error = filter.lastError(); work->partial = true; }
        if (!read) {
            if (!work->partialRequest) { finish(work, Status::ReadFailed); return; }
            work->awaitingDecision = true;
            std::weak_ptr<Work> weak = work;
            try {
                work->partialRequest(!work->graphic->isEmpty(), work->error, [alive, weak](bool accepted) {
                    if (!alive || QThread::currentThread() != alive->thread()) return;
                    if (auto pending = weak.lock()) alive->resolvePartial(pending, accepted);
                });
            } catch (...) {
                if (alive && m_work == work && work->awaitingDecision) finish(work, Status::ResourceLimit);
            }
            return;
        }
        beginValidation(work);
    } catch (...) { if (alive && m_work == work) finish(work, Status::ResourceLimit); }
}

bool LC_OffsetImportSession::snapshotXref(const std::shared_ptr<Work>& work, const QString& path, QByteArray& bytes) {
    if (m_work != work)
        return false;
    const QPointer<LC_OffsetImportSession> alive(this);
    const auto refuse = [&](Status status, const QString& error) {
        if (!work->xrefFailure) {
            work->xrefFailure = status;
            work->xrefError = error;
        }
        return false;
    };
    try {
        if (path.isEmpty())
            return refuse(Status::ReadFailed,
                          tr("An external reference could not be resolved for a bounded import; the drawing was not opened."));

        const auto stamp = LC_OffsetImportSourceStamp::capture(path);
        if (!stamp.valid || stamp.canonicalPath.isEmpty())
            return refuse(Status::ReadFailed,
                          tr("An external reference could not be identified for a bounded import; the drawing was not opened."));
#if defined(Q_OS_UNIX) || defined(Q_OS_WIN)
        if (!stamp.native.valid)
            return refuse(Status::ReadFailed,
                          tr("An external reference file identity could not be verified; the drawing was not opened."));
#endif

        QString key = stamp.canonicalPath;
#ifdef Q_OS_WIN
        key = key.toCaseFolded();
#endif
        const auto cached = work->xrefSnapshots.find(key);
        if (cached != work->xrefSnapshots.end()) {
            bytes = cached->second.bytes;
            return true;
        }
        if (work->xrefSnapshots.size() >= ImportXrefCountLimit)
            return refuse(Status::ResourceLimit, tr("The drawing exceeds the 64-file staged XREF limit."));

        const qint64 used = qint64(work->snapshot.size()) + work->xrefBytes;
        if (used < 0 || used > ImportSnapshotLimit)
            return refuse(Status::ResourceLimit, tr("The host and referenced drawings exceed the 256 MiB staged import limit."));
        const qint64 remaining = ImportSnapshotLimit - used;

        QFile source(path);
        if (!source.open(QIODevice::ReadOnly) || source.isSequential())
            return refuse(Status::ReadFailed,
                          tr("An external reference could not be opened for a bounded import; the drawing was not opened."));
        const qint64 expectedSize = source.size();
        if (expectedSize < 0)
            return refuse(Status::ReadFailed, tr("An external reference size could not be verified; the drawing was not opened."));
        if (expectedSize > remaining)
            return refuse(Status::ResourceLimit, tr("The host and referenced drawings exceed the 256 MiB staged import limit."));
#if defined(Q_OS_UNIX) || defined(Q_OS_WIN)
        if (!stamp.matchesDescriptor(source.handle()))
            return refuse(Status::SourceChanged,
                          tr("An external reference changed while it was being opened; the drawing was not opened."));
#endif

        QByteArray snapshot;
        snapshot.reserve(int(expectedSize));
        while (!source.atEnd()) {
            const QByteArray chunk = source.read(ImportSnapshotChunk);
            if (source.error() != QFileDevice::NoError || chunk.isEmpty())
                return refuse(Status::ReadFailed,
                              tr("An external reference could not be read completely; the drawing was not opened."));
            if (chunk.size() > remaining - snapshot.size())
                return refuse(Status::ResourceLimit, tr("The host and referenced drawings exceed the 256 MiB staged import limit."));
            snapshot.append(chunk);
        }
        if (snapshot.size() != expectedSize || !stamp.matches(path))
            return refuse(Status::SourceChanged,
                          tr("An external reference changed while it was being captured; the drawing was not opened."));
#if defined(Q_OS_UNIX) || defined(Q_OS_WIN)
        if (!stamp.matchesDescriptor(source.handle()))
            return refuse(Status::SourceChanged,
                          tr("An external reference changed while it was being captured; the drawing was not opened."));
#endif
        source.close();

        work->xrefBytes += snapshot.size();
        auto [stored, inserted] = work->xrefSnapshots.emplace(
            key, Work::XrefSnapshot{path, stamp, std::move(snapshot)});
        if (!inserted)
            return refuse(Status::ResourceLimit,
                          tr("An external reference snapshot could not be retained safely; the drawing was not opened."));
        bytes = stored->second.bytes;

        if (m_testAfterXrefSnapshot) {
            auto hook = m_testAfterXrefSnapshot;
            hook();
            if (!alive || alive->m_work != work)
                return false;
        }
        return true;
    }
    catch (...) {
        if (!alive || alive->m_work != work)
            return false;
        return refuse(Status::ResourceLimit,
                      tr("An external reference could not be captured within the staged import limits; the drawing was not opened."));
    }
}

void LC_OffsetImportSession::resolvePartial(const std::shared_ptr<Work>& work, bool accepted) {
    if (m_work != work || !work->awaitingDecision) return;
    work->awaitingDecision = false;
    if (!accepted) { finish(work, Status::ReadFailed); return; }
    work->graphic->setFormatType(RS2::FormatUnknown);
    beginValidation(work);
}

void LC_OffsetImportSession::beginValidation(const std::shared_ptr<Work>& work) {
    if (m_work != work) return;
    const QPointer<LC_OffsetImportSession> alive(this);
    try {
        if (hasCarriers(bool(work->ownedGraphic), *work->budget) && !collectCandidates(*work->graphic, work->candidates)) {
            finish(work, Status::ResourceLimit); return;
        }
        work->downgraded = work->budget->refused;
        m_deadline.start(int(LC_OffsetWorkerClient::Deadlines::commit));
        advance(work);
    } catch (...) { if (alive && m_work == work) finish(work, Status::ResourceLimit); }
}

void LC_OffsetImportSession::advance(const std::shared_ptr<Work>& work) {
    if (m_work != work) return;
    const QPointer<LC_OffsetImportSession> alive(this);
    try {
        if (work->terminal) { finish(work, *work->terminal); return; }
        while (work->index < work->candidates.size() && work->expired) {
            consume(work, {}); if (!alive || m_work != work) return;
        }
        if (work->index == work->candidates.size()) {
            if (m_worker.busy()) {
                QTimer::singleShot(10, this, [alive, work] { if (alive) alive->advance(work); });
            } else finish(work, m_worker.healthyAndIdle() ? Status::Complete : Status::ResourceLimit);
            return;
        }
        const auto count = batchSize(*work);
        const auto requests = requestsFor(*work, count);
        if (requests.empty()) { finish(work, Status::ResourceLimit); return; }
        const auto next = [alive, work] {
            if (alive && alive->m_work == work) QTimer::singleShot(0, alive.data(), [alive, work] { if (alive) alive->advance(work); });
        };
        const auto done = [alive, work, count, next](LC_OffsetWorkerClient::Outcome result) {
            if (!alive || alive->m_work != work || work->expired) return;
            try { alive->accept(work, count, std::move(result)); next(); }
            catch (...) { if (alive && alive->m_work == work) alive->finish(work, Status::ResourceLimit); }
        };
        const bool submitted = count > 1
            ? m_worker.submitBatch(requests, LC_OffsetWorkerClient::Mode::Commit, done)
            : m_worker.submit(requests.front(), LC_OffsetWorkerClient::Mode::Commit, done);
        if (!submitted) {
            LC_OffsetWorkerClient::Outcome refused; refused.status = LC_OffsetWorkerClient::Status::StartFailed;
            accept(work, count, std::move(refused), -1);
            next();
        }
    } catch (...) { if (alive && m_work == work) finish(work, Status::ResourceLimit); }
}

std::size_t LC_OffsetImportSession::batchSize(const Work& work) const {
    return work.index < work.singleUntil ? 1 : std::min(ImportBatchSize, work.candidates.size() - work.index);
}

std::vector<LC_OffsetWorkerRequest::Request> LC_OffsetImportSession::requestsFor(const Work& work, std::size_t count) {
    std::vector<LC_OffsetWorkerRequest::Request> requests;
    for (std::size_t i = work.index; i < work.index + count; ++i) {
        const auto& candidate = work.candidates[i];
        if (!candidateLive(*work.graphic, candidate) || m_request == std::numeric_limits<qint64>::max()) return {};
        const auto& carrier = candidate.entity->carrier();
        const auto operation = carrier.definition.source
            ? decltype(LC_OffsetWorkerRequest::Request::operation){LC_OffsetWorkerRequest::ValidateSourceCache{
                carrier.cache, *carrier.definition.source, {}}}
            : decltype(LC_OffsetWorkerRequest::Request::operation){LC_OffsetWorkerRequest::ValidateCache{
                carrier.cache, carrier.definition.geometry, carrier.tolerance, {}}};
        requests.push_back({{++m_request, work.generation, 0, 0}, operation});
    }
    return requests;
}

void LC_OffsetImportSession::accept(const std::shared_ptr<Work>& work, std::size_t count,
                                    LC_OffsetWorkerClient::Outcome result, int refusal) {
    const bool completed = result.status == LC_OffsetWorkerClient::Status::Completed && result.reaped &&
        result.exactGeometryWorkKnown;
    if (count > 1) {
        // A failed batch is sent again one carrier at a time, so one bad carrier
        // does not cost the others their editable definitions.
        if (completed && result.batch.size() == count) for (auto& completion : result.batch) consume(work, std::move(completion));
        else work->singleUntil = work->index + count;
        return;
    }
    if (!completed) work->budget->report(LC_OffsetImportDiagnostic::Kind::Worker, refusal ? refusal : int(result.status), work->index);
    auto completion = !completed ? nullptr : result.completed ? std::move(result.completed)
        : result.batch.size() == 1 ? std::move(result.batch.front()) : nullptr;
    consume(work, std::move(completion));
}

void LC_OffsetImportSession::consume(const std::shared_ptr<Work>& work, std::unique_ptr<LC_OffsetWorkerCompletion> completion) {
    auto& candidate = work->candidates.at(work->index);
    if (!candidateLive(*work->graphic, candidate)) throw std::runtime_error("Import carrier changed");
    std::unique_ptr<RS_Entity> replacement;
    if (completion) {
        auto native = candidate.entity->carrier().definition.source
            ? completion->nativeValidatedSource(*candidate.entity)
            : completion->native(*candidate.entity);
        if (native && native->setOwnedExtensions(candidate.entity->carrier().definition.reservedFlags,
                                                 candidate.entity->carrier().definition.tail)) {
            replacement = std::move(native); ++work->admitted;
        }
        if (!replacement) {
            const auto* result = std::get_if<LC_OffsetWorkerResult::Native>(&completion->reply().result);
            work->budget->report(LC_OffsetImportDiagnostic::Kind::Validation,
                result ? (result->refusal == LC_OffsetCurveRefusal::None ? -2 : int(result->refusal)) : -1,
                work->index, result && result->checkReason ? int(*result->checkReason) : -1);
        }
    }
    if (!replacement) {
        replacement = fallbackSpline(*candidate.entity);
        ++work->downgraded;
    }
    auto* parent = candidate.parent; const int index = parent->findEntityIndex(candidate.entity);
    replacement->setParent(parent); parent->insertEntity(index, replacement.get()); replacement.release();
    if (!parent->removeEntity(candidate.entity)) throw std::runtime_error("Import carrier replacement failed");
    ++work->index;
}

void LC_OffsetImportSession::finish(const std::shared_ptr<Work>& work, Status status) {
    if (m_work != work) return;
    const QPointer<LC_OffsetImportSession> alive(this);
    m_deadline.stop();
    if (m_worker.busy()) {
        work->terminal = status; m_worker.cancel();
        QTimer::singleShot(10, this, [alive, work] { if (alive) alive->advance(work); });
        return;
    }
    if (!m_worker.healthyAndIdle() && status == Status::Complete) status = Status::ResourceLimit;
    if (status == Status::Complete) {
        try {
            // Carriers beyond the per-file allowance were not queued: they stay ordinary splines,
            // and must be replaced before INSERTs copy them.
            const bool carriers = hasCarriers(bool(work->ownedGraphic), *work->budget);
            if (carriers) work->downgraded += downgradePlaceholders(*work->graphic);
            RS_FilterDXFRW::refreshDeferredOffsetInserts(*work->graphic);
            if (!alive || m_work != work) return;
            if (carriers && containsPlaceholder(*work->graphic)) status = Status::ResourceLimit;
        } catch (...) { status = Status::ResourceLimit; }
    }
    if (!alive || m_work != work) return;
    if (!work->ownedGraphic) work->downgraded += downgradePlaceholders(*work->graphic);
    if (status == Status::ResourceLimit && work->error.isEmpty())
        work->error = tr("Offset import could not be completed within its resource or worker limits");
    Outcome result; result.status = status; result.error = work->error; result.partial = work->partial;
    result.admitted = work->admitted; result.downgraded = work->downgraded;
    result.suppressedDiagnostics = work->budget->suppressedDiagnostics;
    result.diagnostics = std::move(work->budget->diagnostics);
    result.sourceStamp = work->sourceStamp;
    result.sourceUnverified = status == Status::Complete && !work->file.isEmpty() &&
        !work->sourceStamp.matches(work->file);
    if (status == Status::Complete) result.graphic = std::move(work->ownedGraphic);
    auto callback = std::move(work->callback); m_work.reset();
    try { callback(std::move(result)); } catch (...) {}
}
