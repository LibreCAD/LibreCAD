/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef LC_OFFSETCURVE_CACHEIMPORT_FIXTURE_H
#define LC_OFFSETCURVE_CACHEIMPORT_FIXTURE_H

#include "lc_offsetcurve_hostilefile_fixture.h"

namespace {
struct CacheFormat {
    Lane lane;
    bool dwg;
    DRW::Version version;
    const char* suffix;
};

constexpr CacheFormat dxf14{Lane::Binary14, false, DRW::AC1014, "r14.dxf"};
constexpr CacheFormat dxf2000{Lane::Binary2000, false, DRW::AC1015, "r2000.dxf"};
constexpr CacheFormat dwg2000{Lane::Eed2000, true, DRW::AC1015, "r2000.dwg"};
constexpr CacheFormat dxf2018{Lane::Binary18, false, DRW::AC1032, "r2018.dxf"};
constexpr CacheFormat dwg2018{Lane::Eed18, true, DRW::AC1032, "r2018.dwg"};
constexpr std::array cacheFormats{dxf14, dxf2000, dwg2000, dxf2018, dwg2018};

// Some fixtures also exercise the legacy R2000 EED byte-counting path.
LC_OffsetCurveXData::Options cacheEncoding(bool dwg, bool legacyEed = false) {
    namespace xd = LC_OffsetCurveXData;
    xd::Options encoding;
    if (dwg) {
        encoding.eed = true;
        encoding.textEncoding = legacyEed ? xd::TextEncoding::Legacy : xd::TextEncoding::Utf16;
        if (legacyEed)
            encoding.legacyEncodedBytes = [](std::string_view text)
                -> std::optional<std::size_t> { return text.size(); };
    } else {
        encoding.asciiDxf = false;
    }
    return encoding;
}

DRW_Spline typedSplineCarrier(const RS_SplineData& cache, const LC_OffsetSourceDefinition& definition,
                              const LC_OffsetCurveXData::Options& encoding) {
    namespace xd = LC_OffsetCurveXData;
    xd::Definition carrier;
    carrier.source = definition;
    const auto tags = xd::forExport(
        {std::make_shared<DRW_Variant>(1001, std::string("LibreCad"))}, carrier, encoding);
    REQUIRE(tags);
    auto raw = f::raw(1, *tags);
    raw.controllist.clear();
    for (const auto& point : cache.controlPoints)
        raw.controllist.push_back(std::make_shared<DRW_Coord>(point.x, point.y, 0));
    raw.knotslist = cache.knotslist;
    raw.weightlist = cache.weights;
    raw.degree = cache.degree;
    raw.ncontrol = static_cast<std::int32_t>(raw.controllist.size());
    raw.nknots = static_cast<std::int32_t>(raw.knotslist.size());
    return raw;
}

inline RS_SplineData asSpline(const LC_OffsetWorkerRequest::Cutter& item) {
    if (const auto* spline = std::get_if<RS_SplineData>(&item)) return *spline;
    const auto& segment = std::get<LC_OffsetWorkerRequest::Segment>(item);
    RS_SplineData line{1, false};
    line.controlPoints = {segment.start, segment.end};
    line.knotslist = {0, 0, 1, 1};
    line.weights = {1, 1};
    return line;
}

inline auto runImportWorker(LC_OffsetWorkerClient& worker, LC_OffsetWorkerRequest::Request request) {
    std::optional<LC_OffsetWorkerClient::Outcome> outcome;
    REQUIRE(worker.submit(request, LC_OffsetWorkerClient::Mode::Commit,
        [&](LC_OffsetWorkerClient::Outcome completed) { outcome.emplace(std::move(completed)); }));
    QElapsedTimer elapsed;
    elapsed.start();
    while (!outcome) {
        REQUIRE(elapsed.elapsed() < LC_OffsetWorkerClient::Deadlines::commit + 5000);
        QCoreApplication::processEvents(QEventLoop::AllEvents);
        QThread::msleep(1);
    }
    REQUIRE(outcome->status == LC_OffsetWorkerClient::Status::Completed);
    REQUIRE(outcome->completed);
    CHECK(outcome->completed->isJoined());
    CHECK(worker.healthyAndIdle());
    return std::move(outcome->completed);
}
} // namespace

#endif
