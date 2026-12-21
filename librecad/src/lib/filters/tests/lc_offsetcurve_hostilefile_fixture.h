/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef LC_OFFSETCURVE_HOSTILEFILE_FIXTURE_H
#define LC_OFFSETCURVE_HOSTILEFILE_FIXTURE_H

// Shared fixtures of the lc_offsetcurve_hostilefile_tests* test files.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/catch_approx.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <limits>
#include <memory>
#include <numeric>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "lc_offsetcurve_persistence_fixture.h"
#include "lc_curveoffset.h"
#include "lc_hyperbola.h"
#include "../../offset_worker/lc_offsetworkertolerance.h"
#include "../../offset_worker/lc_offsetworkerclient.h"
#include "../../offset_worker/lc_offsetworkersourcecache.h"
#include "lc_offsetimportsession.h"
#include "intern/dwg_dxf_output_transaction.h"
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QPointer>
#include <QProcess>
#include <QStandardPaths>
#include <QThread>
#ifdef Q_OS_UNIX
#include <cerrno>
#include <csignal>
#include <sys/stat.h>
#include <unistd.h>
#endif
#include "rs_layer.h"
#include "rs_block.h"
#include "rs_undo.h"
#include "rs_variable.h"
#include "rs_filterdxfrw.h"
#include "rs_arc.h"
#include "rs_line.h"
#include "rs_polyline.h"
#include "rs_pattern.h"
#ifdef DWGSUPPORT

class LC_DwgReadVersionTestAccess {
public:
    static void beforeOpen(RS_FilterDXFRW& filter, std::function<void()> hook) {
        filter.m_testBeforeDwgOpen = std::move(hook);
    }
    static DRW::Version inputVersion(const RS_FilterDXFRW& filter) { return filter.m_offsetInputVersion; }
    static int numericVersion(const RS_FilterDXFRW& filter) { return filter.m_version; }
    static void prepareHeader(RS_FilterDXFRW& filter, RS_Graphic& graphic, bool dwg) {
        filter.m_graphic = &graphic; filter.m_currentContainer = &graphic;
        filter.m_offsetInputKind = dwg ? RS_FilterDXFRW::OffsetInputKind::Dwg : RS_FilterDXFRW::OffsetInputKind::Dxf;
        filter.m_offsetInputVersion = DRW::AC1015; filter.m_version = 1015;
    }
};
#endif

class LC_OffsetWorkerClientTestAccess {
public:
    static void onStarted(LC_OffsetWorkerClient& worker, std::function<void(QProcess&)> hook) {
        worker.m_testStarted = std::move(hook);
    }
    static bool hasStartHook(const LC_OffsetWorkerClient& worker) { return bool(worker.m_testStarted); }
};
class LC_OffsetImportSessionTestAccess {
public:
    static LC_OffsetWorkerClient& worker(LC_OffsetImportSession& session) { return session.m_worker; }
    static QTimer& deadline(LC_OffsetImportSession& session) { return session.m_deadline; }
    static void afterSnapshotChunk(LC_OffsetImportSession& session, std::function<void()> hook) {
        session.m_testAfterSnapshotChunk = std::move(hook);
    }
    static void beforeSourceOpen(LC_OffsetImportSession& session, std::function<void()> hook) {
        session.m_testBeforeSourceOpen = std::move(hook);
    }
    static void afterRead(LC_OffsetImportSession& session, std::function<void()> hook) {
        session.m_testAfterRead = std::move(hook);
    }
    static void afterXrefSnapshot(LC_OffsetImportSession& session, std::function<void()> hook) {
        session.m_testAfterXrefSnapshot = std::move(hook);
    }
    static void afterSnapshotParse(LC_OffsetImportSession& session,
                                   std::function<void(RS_Graphic&)> hook) {
        session.m_testAfterSnapshotParse = std::move(hook);
    }
};

namespace {
namespace f = lc::test::offset_persistence;

void preserveTypedSourceDwg(const std::filesystem::path& source,
                            const std::string& fileName) {
    const char* directory = std::getenv("LIBRECAD_TYPED_SOURCE_DWG_DIR");
    if (directory == nullptr || *directory == '\0') return;
    std::error_code error;
    std::filesystem::create_directories(directory, error);
    REQUIRE_FALSE(error);
    const bool copied = std::filesystem::copy_file(source,
        std::filesystem::path(directory) / fileName,
        std::filesystem::copy_options::overwrite_existing, error);
    REQUIRE(copied);
    REQUIRE_FALSE(error);
}

std::optional<double> sampledSplineDeviation(const RS_SplineData& expected,
                                             const DRW_Spline& converted,
                                             const int intervals) {
    if (intervals <= 0) return std::nullopt;
    RS_SplineData convertedData{converted.degree, false};
    for (const auto& control : converted.controllist) {
        if (!control) return std::nullopt;
        convertedData.controlPoints.emplace_back(control->x, control->y, control->z);
    }
    convertedData.knotslist = converted.knotslist;
    convertedData.weights = converted.weightlist;
    if (convertedData.weights.empty())
        convertedData.weights.assign(convertedData.controlPoints.size(), 1.0);

    RS_Spline expectedCurve{nullptr, expected};
    RS_Spline convertedCurve{nullptr, std::move(convertedData)};
    if (!expectedCurve.validate() || !convertedCurve.validate()) return std::nullopt;
    double expectedStart = 0.0;
    double expectedEnd = 0.0;
    double convertedStart = 0.0;
    double convertedEnd = 0.0;
    if (!expectedCurve.getParameterDomain(expectedStart, expectedEnd) ||
        !convertedCurve.getParameterDomain(convertedStart, convertedEnd) ||
        convertedStart != expectedStart || convertedEnd != expectedEnd)
        return std::nullopt;

    double maximumDeviation = 0.0;
    for (int sample = 0; sample <= intervals; ++sample) {
        const double fraction = static_cast<double>(sample) / intervals;
        const double parameter = expectedStart +
            fraction * (expectedEnd - expectedStart);
        const auto side = sample == intervals
            ? LC_CurveEvaluationSide::Left
            : LC_CurveEvaluationSide::Right;
        LC_CurveJet expectedJet;
        LC_CurveJet convertedJet;
        if (!expectedCurve.tryEvaluateJet(parameter, side, expectedJet) ||
            !convertedCurve.tryEvaluateJet(parameter, side, convertedJet))
            return std::nullopt;
        maximumDeviation = std::max(maximumDeviation,
                                    expectedJet.point.distanceTo(convertedJet.point));
    }
    return maximumDeviation;
}

double periodicSplineGeometryTolerance(const RS_SplineData& expected,
                                       const double modelScale) {
    double coordinateScale = 1.0;
    for (const RS_Vector& point : expected.controlPoints)
        coordinateScale = std::max({coordinateScale,
                                    std::abs(point.x), std::abs(point.y)});
    return 1e-9 * std::max(1.0, modelScale) +
           8.0 * std::numeric_limits<double>::epsilon() * coordinateScale;
}

inline RS_SplineData asymmetricRationalSpline(const std::size_t degree) {
    constexpr std::array<double, 8> yValues{0.0, 1.5, -.4, 2.2, .3, 1.1, -1.0, .5};
    constexpr std::array<double, 8> weights{.7, 1.5, .6, 1.8, .85, 1.3, 2.0, .9};
    RS_SplineData data;
    data.degree = degree;
    data.type = RS_SplineData::SplineType::ClampedOpen;
    data.savedOpenType = data.type;
    for (std::size_t i = 0; i <= degree + 1; ++i) {
        data.controlPoints.emplace_back(.8 * static_cast<double>(i) + .04 * (i % 2),
                                        yValues[i]);
        data.weights.push_back(weights[i]);
    }
    data.knotslist.insert(data.knotslist.end(), degree + 1, 0.0);
    data.knotslist.push_back(degree == 4 ? .3 : .62);
    data.knotslist.insert(data.knotslist.end(), degree + 1, 1.0);
    return data;
}

struct Setup {
    const bool ready{lc::test::ensureSettings()};
    lc::test::QuietLog quiet;
};

#if defined(DWGSUPPORT) && defined(Q_OS_UNIX)
class ObservedDwgVersionFilter final : public RS_FilterDXFRW {
public:
    DRW::Version observed = DRW::UNKNOWNV;
    int numeric = 0;
    unsigned splines = 0;
    void addSpline(const DRW_Spline* spline) override {
        observed = LC_DwgReadVersionTestAccess::inputVersion(*this);
        numeric = LC_DwgReadVersionTestAccess::numericVersion(*this);
        ++splines;
        RS_FilterDXFRW::addSpline(spline);
    }
};
#endif

enum class Lane { Ascii, Binary14, Binary2000, Binary18, Eed2000, Eed18 };
std::vector<Lane> lanes() {
    std::vector<Lane> result{Lane::Ascii, Lane::Binary14, Lane::Binary18};
#ifdef DWGSUPPORT
    result.insert(result.end(), {Lane::Eed2000, Lane::Eed18});
#endif
    return result;
}
bool isDwg(Lane lane) { return lane == Lane::Eed2000 || lane == Lane::Eed18; }
RS2::FormatType format(Lane lane) {
#ifdef DWGSUPPORT
    if (lane == Lane::Eed2000) return RS2::FormatDWG;
    if (lane == Lane::Eed18) return RS2::FormatDWG2018;
#endif
    if (lane == Lane::Binary2000) return RS2::FormatDXFRW2000;
    return lane == Lane::Binary14 ? RS2::FormatDXFRW14 : RS2::FormatDXFRW2018;
}
void writeInput(const std::filesystem::path& path, Lane lane, const DRW_Spline& raw) {
    switch (lane) {
    case Lane::Ascii: f::put(path, f::ascii(raw)); return;
    case Lane::Binary14: f::binaryDxf(path, raw, DRW::AC1014); return;
    case Lane::Binary2000: f::binaryDxf(path, raw, DRW::AC1015); return;
    case Lane::Binary18: f::binaryDxf(path, raw, DRW::AC1032); return;
#ifdef DWGSUPPORT
    case Lane::Eed2000: f::dwgFile(path, raw, DRW::AC1015); return;
    case Lane::Eed18: f::dwgFile(path, raw, DRW::AC1032); return;
#else
    default: FAIL("DWG fixture requested in a build without DWGSUPPORT");
#endif
    }
}

void writeXrefHost(const std::filesystem::path& path,
                   const std::vector<std::pair<std::string, std::string>>& refs) {
    auto text = f::ascii(f::raw(3));
    const auto entities = text.find("0\nSECTION\n2\nENTITIES\n");
    REQUIRE(entities != std::string::npos);
    text.resize(entities);
    text += "0\nSECTION\n2\nBLOCKS\n";
    for (std::size_t i = 0; i < refs.size(); ++i) {
        const auto blockHandle = "B" + std::to_string(i * 2 + 1);
        const auto endHandle = "B" + std::to_string(i * 2 + 2);
        text += "0\nBLOCK\n5\n" + blockHandle + "\n8\n0\n2\n" + refs[i].first +
            "\n70\n4\n1\n" + refs[i].second +
            "\n10\n0\n20\n0\n30\n0\n0\nENDBLK\n5\n" + endHandle + "\n8\n0\n";
    }
    text += "0\nENDSEC\n0\nSECTION\n2\nENTITIES\n";
    for (std::size_t i = 0; i < refs.size(); ++i) {
        text += "0\nINSERT\n5\nC" + std::to_string(i + 1) + "\n8\n0\n2\n" + refs[i].first +
            "\n10\n0\n20\n0\n30\n0\n";
    }
    text += "0\nENDSEC\n0\nEOF\n";
    f::put(path, text);
}

// The fixture's one carrier, repeated with its own handle each time.
void writeCarriers(const std::filesystem::path& path, std::size_t count) {
    const auto text = f::ascii(f::raw(3));
    const auto begin = text.find("0\nSPLINE\n5\nA1\n"), end = text.find("0\nENDSEC\n0\nEOF\n");
    REQUIRE(begin != std::string::npos); REQUIRE(end != std::string::npos);
    const auto entity = text.substr(begin, end - begin);
    auto result = text.substr(0, begin);
    for (std::size_t i = 0; i < count; ++i) {
        auto copy = entity; copy.replace(copy.find("5\nA1\n"), 5, "5\nC" + std::to_string(i + 1) + "\n");
        result += copy;
    }
    f::put(path, result + text.substr(end));
}

// Counts every helper process the session's worker starts.
LC_OffsetImportSession::Outcome importCounting(const std::filesystem::path& path, int& starts,
                                               std::function<void(QProcess&, int)> started = {}) {
    LC_OffsetImportSession session; auto& worker = LC_OffsetImportSessionTestAccess::worker(session);
    std::function<void(QProcess&)> count = [&](QProcess& process) {
        ++starts; LC_OffsetWorkerClientTestAccess::onStarted(worker, count);
        if (started) started(process, starts);
    };
    LC_OffsetWorkerClientTestAccess::onStarted(worker, count);
    std::optional<LC_OffsetImportSession::Outcome> outcome;
    REQUIRE(session.start(QString::fromStdString(path.string()), RS2::FormatDXFRW2018, RS2::DxfTextEncoding::Declared,
        false, [&](LC_OffsetImportSession::Outcome result) { outcome.emplace(std::move(result)); }));
    QElapsedTimer elapsed; elapsed.start();
    while (!outcome) { REQUIRE(elapsed.elapsed() < 35000); QCoreApplication::processEvents(QEventLoop::AllEvents); QThread::msleep(1); }
    INFO("import error: " << outcome->error.toStdString() << " partial=" << outcome->partial);
    CHECK(outcome->error.isEmpty());
    return std::move(*outcome);
}

LC_OffsetImportSession::Outcome stagedImport(const std::filesystem::path& path, Lane lane, bool acceptPartial = false) {
    LC_OffsetImportSession session;
    std::optional<LC_OffsetImportSession::Outcome> outcome;
    int ticks = 0; QTimer heartbeat; QObject::connect(&heartbeat, &QTimer::timeout, [&] { ++ticks; }); heartbeat.start(0);
    REQUIRE(session.start(QString::fromStdString(path.string()), format(lane), RS2::DxfTextEncoding::Declared,
        acceptPartial, [&](LC_OffsetImportSession::Outcome result) {
            CHECK(LC_OffsetImportSessionTestAccess::worker(session).healthyAndIdle()); outcome.emplace(std::move(result));
        }));
    REQUIRE(session.busy());
    QElapsedTimer elapsed; elapsed.start();
    while (!outcome) {
        REQUIRE(elapsed.elapsed() < 35000);
        QCoreApplication::processEvents(QEventLoop::AllEvents); QThread::msleep(1);
    }
    heartbeat.stop();
    if (outcome->admitted) CHECK(ticks > 0);
    CHECK_FALSE(session.busy()); return std::move(*outcome);
}
std::shared_ptr<DRW_Variant> text(int code, const std::string& value) {
    return std::make_shared<DRW_Variant>(code, value);
}
std::shared_ptr<DRW_Variant> integer(int code, std::int32_t value) {
    return std::make_shared<DRW_Variant>(code, value);
}
f::Tags withTail(const f::Tags& tail) {
    auto payload = f::owned(0x40, false);
    payload.insert(payload.end() - 1, tail.begin(), tail.end());
    return payload;
}
f::Tags repeatedItems(std::size_t count) {
    f::Tags result;
    for (std::size_t i = 0; i < count; ++i) result.push_back(integer(1071, static_cast<std::int32_t>(i)));
    return result;
}
f::Tags nestedItems(unsigned depth) {
    f::Tags result;
    for (unsigned i = 0; i < depth; ++i) result.push_back(text(1002, "{"));
    result.push_back(text(1000, "innermost retained item"));
    for (unsigned i = 0; i < depth; ++i) result.push_back(text(1002, "}"));
    return result;
}

void vectorState(std::ostream& out, const RS_Vector& p) {
    out << p.valid << ':' << f::bits(p.x) << ',' << f::bits(p.y) << ',' << f::bits(p.z) << ';';
}
void stringState(std::ostream& out, const QString& value) {
    out << value.size() << ':';
    for (const auto unit : value) out << unit.unicode() << ',';
    out << ';';
}
void cacheState(std::ostream& out, const RS_SplineData& data) {
    out << data.degree << ':' << static_cast<int>(data.type) << ':' << data.m_closedFlag << data.m_periodicFlag << ':';
    out << static_cast<int>(data.savedOpenType) << ';';
    for (const auto* points : {&data.controlPoints, &data.fitPoints}) {
        out << points->size() << ':';
        for (const auto& p : *points) vectorState(out, p);
    }
    for (const auto* numbers : {&data.knotslist, &data.weights, &data.savedOpenKnots}) {
        out << numbers->size() << ':';
        for (double value : *numbers) out << f::bits(value) << ';';
    }
}
std::string state(RS_Graphic& graphic) {
    std::ostringstream out;
    bool undo = false, redo = false;
    graphic.collectUndoState(undo, redo);
    out << graphic.count() << graphic.isModified() << undo << redo << ';';
    out << static_cast<const RS_Undo&>(graphic);
    out << static_cast<int>(graphic.getFormatType()) << ':'; stringState(out, graphic.getFilename());
    out << graphic.getVariableDictObjectRef()->isModified() << ';';
    const auto variables = graphic.getVariableDict();
    auto keys = variables.keys(); std::sort(keys.begin(), keys.end());
    for (const auto& key : keys) {
        stringState(out, key);
        const auto& value = variables[key];
        out << value.getCode() << ':' << static_cast<int>(value.getType()) << ':';
        stringState(out, value.getString()); out << value.getInt() << ':' << f::bits(value.getDouble()) << ';';
        vectorState(out, value.getVector());
    }
    REQUIRE(graphic.count() < 8);
    for (const auto* entity : graphic) {
        REQUIRE(entity);
        out << entity << ':' << entity->getParent() << ':' << entity->getLayer() << ':' << entity->getId() << ':';
        out << entity->rtti() << ':' << entity->getFlags() << ':' << entity->sourceHandle() << ':';
        out << entity->xDictHandle() << ':' << entity->lineage() << ':' << entity->ownerLineage() << ';';
        for (auto handle : entity->reactorHandles()) out << handle << ',';
        out << f::tagsState(entity->getDrwExtData()) << ';';
        for (const auto& tag : entity->getDrwExtData()) out << tag.get() << ',';
        vectorState(out, entity->getStartpoint()); vectorState(out, entity->getEndpoint());
        if (const auto* spline = dynamic_cast<const RS_Spline*>(entity)) {
            cacheState(out, spline->getData()); REQUIRE(spline->count() < 128);
            for (const auto* child : *spline) {
                REQUIRE(child); out << child << ':' << child->getParent() << ':' << child->getFlags() << ':';
                vectorState(out, child->getStartpoint()); vectorState(out, child->getEndpoint());
            }
        }
        if (const auto* curve = dynamic_cast<const LC_OffsetCurve*>(entity)) {
            const auto& d = curve->definition();
            vectorState(out, d.basis.center); vectorState(out, d.basis.majorP);
            for (double value : {d.basis.ratio, d.basis.angle1, d.basis.angle2, d.distance, d.relTolerance}) out << f::bits(value) << ';';
            out << d.basis.reversed << d.basis.isArc << d.towardCentre << d.cacheReversed << curve->isDefined() << ':';
            out << curve->unknownOwnedFlags() << ':' << f::bits(curve->checkedWorldTolerance()) << ';';
            for (const auto& item : curve->unknownOwnedTail()) {
                out << item.code << ':' << item.value.index() << ':';
                std::visit([&](const auto& value) {
                    using T = std::decay_t<decltype(value)>;
                    if constexpr (std::is_same_v<T, QString>) stringState(out, value);
                    else if constexpr (std::is_same_v<T, RS_Vector>) vectorState(out, value);
                    else if constexpr (std::is_same_v<T, double>) out << f::bits(value);
                    else out << value;
                }, item.value);
            }
            for (const auto& grip : curve->cachedDefinitionGrips()) vectorState(out, grip);
        }
    }
    return out.str();
}
struct Snapshot {
    RS_Graphic& graphic;
    std::string before;
    std::vector<RS_Pen> pens;
    explicit Snapshot(RS_Graphic& graphic) : graphic(graphic), before(state(graphic)) {
        for (const auto* entity : graphic) pens.push_back(entity->getPen(false));
    }
    void check() const {
        CHECK(state(graphic) == before);
        std::size_t i = 0;
        for (const auto* entity : graphic) { REQUIRE(i < pens.size()); CHECK(entity->getPen(false) == pens[i++]); }
        CHECK(i == pens.size());
    }
};

void checkTail(const LC_OffsetCurve& curve, const f::Tags& expected) {
    const auto& actual = curve.unknownOwnedTail(); REQUIRE(actual.size() == expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) {
        CAPTURE(i); REQUIRE(expected[i]); CHECK(actual[i].code == expected[i]->code());
        const auto& value = actual[i].value;
        switch (expected[i]->type()) {
        case DRW_Variant::STRING:
            REQUIRE(std::holds_alternative<QString>(value));
            CHECK(std::get<QString>(value).toUtf8().toStdString() == *expected[i]->content.s); break;
        case DRW_Variant::INTEGER:
            if (expected[i]->code() == 1070) {
                REQUIRE(std::holds_alternative<std::int16_t>(value)); CHECK(std::get<std::int16_t>(value) == expected[i]->i_val());
            } else {
                REQUIRE(std::holds_alternative<std::int32_t>(value)); CHECK(std::get<std::int32_t>(value) == expected[i]->i_val());
            }
            break;
        case DRW_Variant::DOUBLE:
            REQUIRE(std::holds_alternative<double>(value)); CHECK(f::bits(std::get<double>(value)) == f::bits(expected[i]->d_val())); break;
        case DRW_Variant::COORD: {
            REQUIRE(std::holds_alternative<RS_Vector>(value));
            const auto& p = std::get<RS_Vector>(value); const auto& q = *expected[i]->coord();
            CHECK(f::bits(p.x) == f::bits(q.x)); CHECK(f::bits(p.y) == f::bits(q.y)); CHECK(f::bits(p.z) == f::bits(q.z)); break;
        }
        default: FAIL("Expected safe tail must be a representable typed scalar");
        }
    }
}

// The raw codec read is mandatory: it proves the hostile records reached the
// adapter, rather than letting a writer's normalization satisfy the assertion.
void fileCase(Lane lane, const f::Tags& payload, bool editable,
              const f::Tags& remainder = {}, const f::Tags& tail = {},
              const f::Tags* decodedPayload = nullptr) {
    CAPTURE(static_cast<int>(lane));
    lc::test::OutputDirectory directory("offset-hostile-file-case");
    const auto input = directory.file(isDwg(lane) ? "input.dwg" : "input.dxf");
    writeInput(input, lane, f::raw(3, f::metadata(payload)));
    const auto decoded = f::readCodec(input, isDwg(lane)); REQUIRE(decoded.splines.size() == 1);
    REQUIRE(f::tagsState(decoded.splines.front().extData) == f::tagsState(f::metadata(decodedPayload ? *decodedPayload : payload)));
    RS_Graphic graphic; REQUIRE(lc::test::importDrawing(graphic, input, format(lane)));
    auto* entity = f::sole(graphic); REQUIRE(entity); f::foreign(*entity);
    CHECK(entity->isVisible()); CHECK(entity->getLength() > 0); CHECK(entity->getParent() == &graphic);
    CHECK(f::tagsState(entity->getDrwExtData()) == f::tagsState(f::metadata(remainder)));
    if (editable) {
        auto* curve = f::native(graphic, 3); CHECK(curve->unknownOwnedFlags() == 0x40); checkTail(*curve, tail);
    } else {
        CHECK(entity->rtti() == RS2::EntitySpline); CHECK(dynamic_cast<LC_OffsetCurve*>(entity) == nullptr);
    }
    Snapshot before(graphic);
    const auto output = directory.file(isDwg(lane) ? "saved.dwg" : "saved.dxf");
    REQUIRE(lc::test::exportDrawing(graphic, output, format(lane))); before.check();
    const auto saved = f::readCodec(output, isDwg(lane)); REQUIRE(saved.splines.size() == 1); CHECK(saved.ellipses == 0);
    auto expectedOwn = f::application(f::metadata(remainder), "LibreCad");
    if (editable) f::append(expectedOwn, withTail(tail));
    CHECK(f::tagsState(f::application(saved.splines.front().extData, "LibreCad")) == f::tagsState(expectedOwn));
    CHECK(f::tagsState(f::application(saved.splines.front().extData, "FOREIGN_A")) == f::tagsState(f::foreignBefore()));
    CHECK(f::tagsState(f::application(saved.splines.front().extData, "FOREIGN_B")) == f::tagsState(f::foreignAfter()));
    const auto controls = f::controls(3); REQUIRE(saved.splines.front().controllist.size() == controls.size());
    for (std::size_t i = 0; i < controls.size(); ++i) {
        const auto& actual = saved.splines.front().controllist[i]; REQUIRE(actual);
        CHECK(f::bits(actual->x) == f::bits(controls[i].x)); CHECK(f::bits(actual->y) == f::bits(controls[i].y)); CHECK(actual->z == 0);
    }
    RS_Graphic reopened; REQUIRE(lc::test::importDrawing(reopened, output, format(lane)));
    if (editable) checkTail(*f::native(reopened, 3), tail);
    else CHECK(f::sole(reopened)->rtti() == RS2::EntitySpline);
    CHECK(f::tagsState(f::sole(reopened)->getDrwExtData()) == f::tagsState(f::metadata(remainder)));
    before.check();
}

void allFiles(const f::Tags& payload, bool editable, const f::Tags& remainder = {}, const f::Tags& tail = {}) {
    for (auto lane : lanes()) fileCase(lane, payload, editable, remainder, tail);
}
void replaceUnique(std::string& bytes, const std::string& oldValue, const std::string& newValue) {
    const auto position = bytes.find(oldValue); REQUIRE(position != std::string::npos);
    REQUIRE(bytes.find(oldValue, position + oldValue.size()) == std::string::npos);
    bytes.replace(position, oldValue.size(), newValue);
}
void codecRefuses(const std::filesystem::path& path) {
    f::Capture capture;
    dxfRW reader(path.string().c_str()); CHECK_FALSE(reader.read(&capture, false)); CHECK(capture.splines.empty());
    RS_Graphic graphic; CHECK_FALSE(lc::test::importDrawing(graphic, path, RS2::FormatDXFRW2018));
    for (const auto* entity : graphic) if (entity) CHECK(entity->rtti() != RS2::EntityOffsetCurve);
}
void seedHistory(lc::test::EditableDrawing& drawing) {
    auto* marker = new RS_Line(&drawing.m_graphic, RS_Vector(-2, -3), RS_Vector(-1, -3));
    drawing.modify([&](LC_DocumentModificationBatch& batch) { batch.add(marker); });
    REQUIRE(drawing.m_graphic.undo()); REQUIRE(marker->isDeleted());
    bool undo = false, redo = false; drawing.m_graphic.collectUndoState(undo, redo); REQUIRE(redo);
    drawing.m_graphic.addVariable("$G_HOSTILE_SENTINEL", "retained variables", 1);
}
}

#ifdef DWGSUPPORT

namespace {
f::Tags eedUnit(bool unicode, bool over) {
    f::Tags result{text(1002, "{")};
    if (unicode) {
        // 2 + (3 + 2*32764) + 2 == 65535; one more UTF-16 unit gives 65537.
        result.push_back(text(1000, std::string(over ? 32765 : 32764, 'x')));
    } else {
        // 2 + 253*(4+255) + (4+0) + 2 == 65535; one extra byte gives 65536.
        for (unsigned i = 0; i < 253; ++i) result.push_back(text(1000, std::string(255, 'x')));
        result.push_back(text(1000, over ? "x" : ""));
    }
    result.push_back(text(1002, "}")); return result;
}
void addForeignUnit(LC_OffsetCurve& curve, const f::Tags& unit) {
    auto tags = curve.getDrwExtData();
    // Reuse the real input's registered APPID, not a missing-reference failure.
    const auto next = std::find_if(tags.begin() + 1, tags.end(), [](const auto& tag) { return tag->code() == 1001; });
    REQUIRE(next != tags.end()); tags.insert(next, unit.begin(), unit.end()); curve.setDrwExtData(tags);
}
}
#endif

namespace {
class ThrowAfterEntities final : public RS_FilterDXFRW {
public:
    bool throwNext = true;
    unsigned visits = 0;
    void writeEntities() override {
        RS_FilterDXFRW::writeEntities(); ++visits;
        if (throwNext) { throwNext = false; throw std::runtime_error("test failure after actual native entity serialization"); }
    }
};
struct Verification {
    unsigned calls = 0;
    static bool visit(const std::filesystem::path&, void* context) {
        ++static_cast<Verification*>(context)->calls; return true;
    }
};
}

#endif
