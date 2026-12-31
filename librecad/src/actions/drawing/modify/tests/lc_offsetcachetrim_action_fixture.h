/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef LC_OFFSETCACHETRIM_ACTION_FIXTURE_H
#define LC_OFFSETCACHETRIM_ACTION_FIXTURE_H

// Shared fixtures of the lc_offsetcachetrim_action_tests* test files.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <sstream>
#include <functional>
#include <filesystem>
#include <boost/multiprecision/cpp_int.hpp>
#include <limits>
#include <utility>
#include <QPointer>
#include <QScopeGuard>
#include <QMouseEvent>
#include "lc_action_modify_trim.h"
#include "../../../../lib/offset_worker/lc_offsetworkerclient.h"
#include <QCoreApplication>
#include <QDebug>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QThread>
#include <QProcess>
#include <QTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QStandardPaths>
#ifdef Q_OS_UNIX
#include <cerrno>
#include <csignal>
#include <unistd.h>
#endif
#include "lc_actiontestsupport.h"
#include "lc_graphicviewport.h"
#include "lc_offsetcurve.h"
#include "lc_offsetcachetrim.h"
#include "lc_offsetcurveeditsnapshot.h"
#include "lc_offsetcurvexdata.h"
#include "lc_action_offsetcurve_updatesource.h"
#include "lc_curveoffset.h"
#include "lc_hyperbola.h"
#include "lc_parabola.h"
#include "lc_splinepoints.h"
#include "lc_offsetcurveactiontestsupport.h"
#include "lc_filtertestsupport.h"
#include "rs_arc.h"
#include "rs_circle.h"
#include "rs_ellipse.h"
#include "rs_layer.h"
#include "rs_line.h"
#include "rs_modification.h"
#include "rs_preview.h"
#include "rs_polyline.h"
#include "lc_undosection.h"
#include "rs_selection.h"

namespace {
std::unique_ptr<LC_OffsetWorkerCompletion> joinedTrimWorker(
    const LC_OffsetWorkerRequest::Request& request);

using OracleRational = boost::multiprecision::cpp_rational;
using OraclePolynomial = std::vector<OracleRational>;

void trimPolynomial(OraclePolynomial& p) {
    while (p.size() > 1 && p.back() == 0) p.pop_back();
}

OraclePolynomial addPolynomial(OraclePolynomial a, const OraclePolynomial& b) {
    a.resize(std::max(a.size(), b.size()), OracleRational{0});
    for (std::size_t i = 0; i < b.size(); ++i) a[i] += b[i];
    trimPolynomial(a);
    return a;
}

OraclePolynomial multiplyPolynomial(const OraclePolynomial& a, const OraclePolynomial& b) {
    OraclePolynomial out(a.size() + b.size() - 1, OracleRational{0});
    for (std::size_t i = 0; i < a.size(); ++i)
        for (std::size_t j = 0; j < b.size(); ++j) out[i + j] += a[i] * b[j];
    trimPolynomial(out);
    return out;
}

OraclePolynomial derivativePolynomial(const OraclePolynomial& p) {
    if (p.size() < 2) return {OracleRational{0}};
    OraclePolynomial out(p.size() - 1);
    for (std::size_t i = 1; i < p.size(); ++i) out[i - 1] = OracleRational{i} * p[i];
    trimPolynomial(out);
    return out;
}

OracleRational evaluatePolynomial(const OraclePolynomial& p, const OracleRational& x) {
    OracleRational value{0};
    for (auto it = p.rbegin(); it != p.rend(); ++it) value = value * x + *it;
    return value;
}

OraclePolynomial remainderPolynomial(OraclePolynomial a, const OraclePolynomial& b) {
    trimPolynomial(a);
    if (b.size() == 1 && b.front() == 0) return {OracleRational{0}};
    while (!(a.size() == 1 && a.front() == 0) && a.size() >= b.size()) {
        const std::size_t shift = a.size() - b.size();
        const OracleRational factor = a.back() / b.back();
        for (std::size_t i = 0; i < b.size(); ++i) a[shift + i] -= factor * b[i];
        trimPolynomial(a);
    }
    return a;
}

std::vector<OraclePolynomial> sturmSequence(const OraclePolynomial& input) {
    OraclePolynomial p = input;
    trimPolynomial(p);
    if (p.size() < 2) return {p};
    std::vector<OraclePolynomial> sequence{p, derivativePolynomial(p)};
    while (!(sequence.back().size() == 1 && sequence.back().front() == 0)) {
        OraclePolynomial remainder = remainderPolynomial(
            sequence[sequence.size() - 2], sequence.back());
        if (remainder.size() == 1 && remainder.front() == 0) break;
        for (auto& coefficient : remainder) coefficient = -coefficient;
        sequence.push_back(std::move(remainder));
    }
    return sequence;
}

int sturmVariations(const std::vector<OraclePolynomial>& sequence,
                    const OracleRational& x) {
    int variations = 0;
    int previous = 0;
    for (const auto& polynomial : sequence) {
        const auto value = evaluatePolynomial(polynomial, x);
        const int sign = value > 0 ? 1 : value < 0 ? -1 : 0;
        if (!sign) continue;
        if (previous && previous != sign) ++variations;
        previous = sign;
    }
    return variations;
}

int sturmRootCount(const std::vector<OraclePolynomial>& sequence,
                   const OracleRational& lo, const OracleRational& hi) {
    return sturmVariations(sequence, lo) - sturmVariations(sequence, hi);
}

OraclePolynomial divideLinearFactor(const OraclePolynomial& p,
                                    const OracleRational& root) {
    OraclePolynomial quotient(p.size() - 1, OracleRational{0});
    quotient.back() = p.back();
    for (std::size_t i = quotient.size() - 1; i > 0; --i)
        quotient[i - 1] = p[i] + root * quotient[i];
    trimPolynomial(quotient);
    return quotient;
}

struct OracleRootInterval { OracleRational lo, hi; };

void isolateRoots(const OraclePolynomial& polynomial,
                  const std::vector<OraclePolynomial>& sequence,
                  const OracleRational& lo, const OracleRational& hi,
                  const int count, const unsigned depth,
                  std::vector<OracleRootInterval>& roots) {
    if (!count) return;
    if (count == 1 && depth >= 56) {
        roots.push_back({lo, hi});
        return;
    }
    const OracleRational middle = (lo + hi) / 2;
    if (evaluatePolynomial(polynomial, middle) == 0) {
        roots.push_back({middle, middle});
        const OraclePolynomial quotient = divideLinearFactor(polynomial, middle);
        const auto quotientSturm = sturmSequence(quotient);
        isolateRoots(quotient, quotientSturm, OracleRational{0}, OracleRational{1},
            sturmRootCount(quotientSturm, OracleRational{0}, OracleRational{1}), 0, roots);
        return;
    }
    const int leftCount = sturmRootCount(sequence, lo, middle);
    const int rightCount = sturmRootCount(sequence, middle, hi);
    if (leftCount + rightCount != count || depth >= 128) return;
    isolateRoots(polynomial, sequence, lo, middle, leftCount, depth + 1, roots);
    isolateRoots(polynomial, sequence, middle, hi, rightCount, depth + 1, roots);
}

OraclePolynomial cubicBezierCoordinate(const std::array<OracleRational, 4>& p) {
    return {p[0], 3 * (p[1] - p[0]),
        3 * (p[0] - 2 * p[1] + p[2]),
        -p[0] + 3 * p[1] - 3 * p[2] + p[3]};
}

struct CircleBezierOracle {
    bool valid = false;
    std::size_t distinctRoots = 0;
    std::size_t repeatedRoots = 0;
    double minimumSeparation = 0;
    double selectedArcSweep = 0;
    double selectedArcMargin = 0;
    double maximumAngularError = 0;
};

CircleBezierOracle exactCircleBezierOracle(const RS_SplineData& cache,
    const RS_Vector& center, const double radius, const RS_Vector& pick) {
    CircleBezierOracle result;
    if (cache.degree != 3 || cache.type != RS_SplineData::SplineType::ClampedOpen ||
        cache.controlPoints.size() < 4 || (cache.controlPoints.size() - 1) % 3 ||
        cache.weights.size() != cache.controlPoints.size() ||
        cache.knotslist.size() != cache.controlPoints.size() + 4 || !(radius > 0) ||
        !std::isfinite(radius)) return result;
    if (!std::all_of(cache.weights.begin(), cache.weights.end(),
                     [](double weight) { return weight == 1.0; })) return result;
    const std::size_t spanCount = (cache.controlPoints.size() - 1) / 3;
    std::vector<double> expectedKnots(4, 0.0);
    for (std::size_t span = 1; span < spanCount; ++span)
        expectedKnots.insert(expectedKnots.end(), 3, double(span));
    expectedKnots.insert(expectedKnots.end(), 4, double(spanCount));
    if (cache.knotslist != expectedKnots) return result;

    struct RootPoint { RS_Vector point; double angle; double positionError; };
    std::vector<RootPoint> rootPoints;
    const OracleRational exactRadius{radius};
    const OracleRational radiusSquared = exactRadius * exactRadius;
    const OracleRational cx{center.x}, cy{center.y};
    for (std::size_t offset = 0; offset + 3 < cache.controlPoints.size(); offset += 3) {
        std::array<OracleRational, 4> xControls, yControls;
        OracleRational minX, maxX, minY, maxY;
        for (std::size_t i = 0; i < 4; ++i) {
            const auto& point = cache.controlPoints[offset + i];
            if (!std::isfinite(point.x) || !std::isfinite(point.y)) return result;
            xControls[i] = OracleRational{point.x} - cx;
            yControls[i] = OracleRational{point.y} - cy;
            if (i == 0) minX = maxX = xControls[i], minY = maxY = yControls[i];
            else {
                minX = std::min(minX, xControls[i]); maxX = std::max(maxX, xControls[i]);
                minY = std::min(minY, yControls[i]); maxY = std::max(maxY, yControls[i]);
            }
        }
        // Bezier convex hull exclusion avoids constructing exact polynomials
        // for spans that cannot meet the circle's bounding square.
        if (minX > exactRadius || maxX < -exactRadius ||
            minY > exactRadius || maxY < -exactRadius) continue;

        const auto x = cubicBezierCoordinate(xControls);
        const auto y = cubicBezierCoordinate(yControls);
        OraclePolynomial implicit = addPolynomial(multiplyPolynomial(x, x),
                                                   multiplyPolynomial(y, y));
        implicit[0] -= radiusSquared;
        trimPolynomial(implicit);
        if (evaluatePolynomial(implicit, OracleRational{0}) == 0 ||
            evaluatePolynomial(implicit, OracleRational{1}) == 0) return result;
        const auto sturm = sturmSequence(implicit);
        const int count = sturmRootCount(sturm, OracleRational{0}, OracleRational{1});
        if (count < 0) return result;
        result.distinctRoots += std::size_t(count);

        const auto& gcd = sturm.back();
        if (gcd.size() > 1) {
            const auto gcdSturm = sturmSequence(gcd);
            const int repeated = sturmRootCount(gcdSturm, OracleRational{0}, OracleRational{1});
            if (repeated < 0) return result;
            result.repeatedRoots += std::size_t(repeated);
        }

        std::vector<OracleRootInterval> intervals;
        isolateRoots(implicit, sturm, OracleRational{0}, OracleRational{1}, count, 0, intervals);
        if (intervals.size() != std::size_t(count)) return result;
        const auto derivativeBound = [](const OraclePolynomial& coordinate) {
            OracleRational bound{0};
            for (std::size_t i = 1; i < coordinate.size(); ++i) {
                OracleRational term = OracleRational{i} * coordinate[i];
                if (term < 0) term = -term;
                bound += term;
            }
            double converted = bound.convert_to<double>();
            if (converted > 0)
                converted = std::nextafter(converted, std::numeric_limits<double>::infinity());
            return converted;
        };
        const double speedBound = std::nextafter(std::hypot(derivativeBound(x),
            derivativeBound(y)), std::numeric_limits<double>::infinity());
        for (const auto& interval : intervals) {
            const OracleRational parameter = (interval.lo + interval.hi) / 2;
            const double localX = evaluatePolynomial(x, parameter).convert_to<double>();
            const double localY = evaluatePolynomial(y, parameter).convert_to<double>();
            const auto ulp = [](double value) {
                return std::max(value - std::nextafter(value, -INFINITY),
                    std::nextafter(value, INFINITY) - value);
            };
            const double halfWidth = ((interval.hi - interval.lo) / 2).convert_to<double>();
            const double parameterRadius = std::nextafter(halfWidth,
                std::numeric_limits<double>::infinity());
            const double motionError = std::nextafter(speedBound * parameterRadius,
                std::numeric_limits<double>::infinity());
            const double coordinateError = std::nextafter(std::hypot(ulp(localX), ulp(localY)),
                std::numeric_limits<double>::infinity());
            const double positionError = std::nextafter(motionError + coordinateError,
                std::numeric_limits<double>::infinity());
            if (!std::isfinite(positionError) || !(positionError < radius / 2)) return result;
            const double angularError = std::nextafter(std::asin(positionError /
                (radius - positionError)) + 64 * std::numeric_limits<double>::epsilon(),
                std::numeric_limits<double>::infinity());
            result.maximumAngularError = std::max(result.maximumAngularError, angularError);
            rootPoints.push_back({{localX, localY}, std::atan2(localY, localX),
                                  positionError});
        }
    }
    if (!result.distinctRoots || rootPoints.size() != result.distinctRoots) return result;

    result.minimumSeparation = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < rootPoints.size(); ++i) {
        for (std::size_t j = i + 1; j < rootPoints.size(); ++j) {
            const auto delta = rootPoints[i].point - rootPoints[j].point;
            const double centerDistance = std::nextafter(std::hypot(delta.x, delta.y), 0.0);
            const double lower = std::nextafter(centerDistance - rootPoints[i].positionError -
                rootPoints[j].positionError, -std::numeric_limits<double>::infinity());
            result.minimumSeparation = std::min(result.minimumSeparation, lower);
        }
    }

    if (rootPoints.size() >= 2) {
        std::vector<double> angles;
        angles.reserve(rootPoints.size());
        for (const auto& root : rootPoints) {
            double angle = root.angle;
            if (angle < 0) angle += 2 * M_PI;
            angles.push_back(angle);
        }
        std::sort(angles.begin(), angles.end());
        double pickAngle = std::atan2(pick.y - center.y, pick.x - center.x);
        if (pickAngle < 0) pickAngle += 2 * M_PI;
        for (std::size_t i = 0; i < angles.size(); ++i) {
            const double start = angles[i];
            const double end = i + 1 < angles.size() ? angles[i + 1] : angles[0] + 2 * M_PI;
            const double selected = pickAngle < start ? pickAngle + 2 * M_PI : pickAngle;
            if (selected > start && selected < end) {
                result.selectedArcSweep = end - start;
                result.selectedArcMargin = std::min(selected - start, end - selected);
                break;
            }
        }
    }
    result.valid = true;
    return result;
}
}

class LC_OffsetTrimWorkerTestAccess {
public:
    static void deadline(LC_OffsetTrimWorker& worker, qint64 value) { worker.m_commitLimit = value; }
    static bool clientBusy(const LC_OffsetTrimWorker& worker) { return worker.m_client.busy(); }
    static bool processRunning(const LC_OffsetTrimWorker& worker) {
        const auto& process = worker.m_client.m_process;
        return process && process->state() == QProcess::Running && process->processId() > 0;
    }
    static int processState(const LC_OffsetTrimWorker& worker) {
        const auto& process = worker.m_client.m_process;
        return process ? int(process->state()) : -1;
    }
    static void previewDeadline(LC_OffsetTrimWorker& worker, qint64 value) { worker.m_previewLimit = value; }
    static auto previewDeadlines(const LC_OffsetTrimWorker& worker) {
        return std::pair{worker.m_previewLimit, worker.m_client.m_previewLimit};
    }
    static void clientPreviewDeadline(LC_OffsetTrimWorker& worker, qint64 value) {
        worker.m_client.m_previewLimit = value;
    }
    static void onStarted(LC_OffsetTrimWorker& worker, std::function<void(QProcess&)> hook) {
        worker.m_client.m_testStarted = std::move(hook);
    }
};

class LC_ActionModifyTrimTestAccess {
public:
    static LC_OffsetTrimWorker& worker(LC_ActionModifyTrim& action) { return *action.nativeTrimWorkerForTest(); }
    static void previewDeadline(LC_ActionModifyTrim& action, qint64 value) {
        action.setNativeTrimPreviewDeadlineForTest(value);
    }
    static void applyProfilePreviewTimeout(LC_ActionModifyTrim& action,
            qint64 requested = qEnvironmentVariableIntValue("LIBRECAD_TEST_OFFSET_WORKER_TIMEOUT_MS")) {
        if (requested <= 0) return;
        using Limits = LC_OffsetWorkerClient::Deadlines;
        const auto limit = std::clamp(requested, Limits::preview, Limits::commit);
        previewDeadline(action, limit);
        auto& trim = worker(action);
        LC_OffsetTrimWorkerTestAccess::previewDeadline(trim, limit);
        LC_OffsetTrimWorkerTestAccess::clientPreviewDeadline(trim, limit);
    }
    static QString previewDiagnostic(const LC_ActionModifyTrim& action) {
        return action.nativeTrimPreviewDiagnosticForTest();
    }
};

namespace {
constexpr unsigned highOriginTypedRow(bool largestFrame, unsigned sourceFamily,
                                      bool towardCentre, bool splineFirst) {
    return ((unsigned(largestFrame) * 11 + sourceFamily) * 2 +
            unsigned(towardCentre)) * 2 + unsigned(splineFirst);
}

class PreviewStateTrace {
public:
    void record(qint64 elapsed, bool workerBusy, bool clientBusy, int processState) {
        const QString state = QStringLiteral("worker=%1 client=%2 process=%3")
                                  .arg(workerBusy).arg(clientBusy).arg(processState);
        if (state == m_lastState) return;
        m_lastState = state;
        if (m_entries.size() < 32)
            m_entries.append(QStringLiteral("%1ms %2").arg(elapsed).arg(state));
        else
            m_truncated = true;
    }
    QString describe() const {
        QString result = m_entries.join(QStringLiteral("; "));
        if (m_truncated) result += QStringLiteral("; truncated");
        return result;
    }
private:
    QString m_lastState;
    QStringList m_entries;
    bool m_truncated = false;
};

class PreviewStateSampler {
public:
    PreviewStateSampler(LC_OffsetTrimWorker& worker, bool enabled)
        : m_worker(worker), m_enabled(enabled) {
        if (!m_enabled) return;
        m_clock.start();
        sample();
        m_timer.setInterval(10);
        QObject::connect(&m_timer, &QTimer::timeout, &m_timer, [this] { sample(); });
        m_timer.start();
    }
    void sample() {
        if (!m_enabled) return;
        m_trace.record(m_clock.elapsed(), m_worker.busy(),
            LC_OffsetTrimWorkerTestAccess::clientBusy(m_worker),
            LC_OffsetTrimWorkerTestAccess::processState(m_worker));
    }
    void stop() {
        if (!m_enabled) return;
        sample();
        m_timer.stop();
        m_elapsed = m_clock.elapsed();
    }
    qint64 elapsed() const { return m_elapsed; }
    QString describe() const { return m_trace.describe(); }
private:
    LC_OffsetTrimWorker& m_worker;
    bool m_enabled;
    PreviewStateTrace m_trace;
    QElapsedTimer m_clock;
    QTimer m_timer;
    qint64 m_elapsed = -1;
};

class Messages final : public LC_ActionContext {
public:
    QStringList messages;
    void commandMessage(const QString& s) override { messages << s; }
};
template<bool Both> class CacheTrim final : public LC_ActionModifyTrim {
public:
    explicit CacheTrim(LC_ActionContext* c) : LC_ActionModifyTrim(c, Both) {}
    LC_StoredCacheTrimOptions options;
    mutable std::function<void()> onOptionsRead;
    using LC_ActionModifyTrim::ChooseLimitEntity;
    using LC_ActionModifyTrim::ChooseTrimEntity;
    using RS_PreviewActionInterface::m_preview;
    void contextTarget(RS_Entity* e, RS_Vector p) { doInitWithContextEntity(e, p); }
    void guardedHoverAsync(RS_Vector p) { auto e = lc::test::eventAt(p.x, p.y); onMouseMoveEvent(getStatus(), &e); }
    void guardedHover(RS_Vector p) { guardedHoverAsync(p); waitForTrim(); }
    void cancel() { auto e = lc::test::eventAt(0, 0); onMouseRightButtonRelease(getStatus(), &e); }
    RS_Entity* retainedLimit() const { return m_limitEntity; }
    void stalePublicEvents() {
        QMouseEvent move(QEvent::MouseMove, QPointF{1, 1}, QPointF{1, 1}, Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        mouseMoveEvent(&move);
        QMouseEvent press(QEvent::MouseButtonPress, QPointF{1, 1}, QPointF{1, 1}, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        mousePressEvent(&press);
        QMouseEvent release(QEvent::MouseButtonRelease, QPointF{1, 1}, QPointF{1, 1}, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        mouseReleaseEvent(&release);
        QMouseEvent cancel(QEvent::MouseButtonRelease, QPointF{1, 1}, QPointF{1, 1}, Qt::RightButton, Qt::NoButton, Qt::NoModifier);
        mouseReleaseEvent(&cancel);
    }
    bool pending() const { return hasPendingNativeTrim(); }
    void togglePreviewRefs() { m_showRefEntitiesOnPreview = !m_showRefEntitiesOnPreview; }
    void waitForTrim() {
        QElapsedTimer elapsed; elapsed.start();
        while (pending() && elapsed.elapsed() < 35000) {
            QCoreApplication::processEvents(QEventLoop::AllEvents); QThread::msleep(1);
        }
        REQUIRE_FALSE(pending());
    }
    void clickAsync(RS_Vector p) { auto e = lc::test::eventAt(p.x, p.y); onMouseLeftButtonRelease(getStatus(), &e); }
    void click(RS_Vector p) { clickAsync(p); waitForTrim(); }
    RS_Entity* caughtAt(RS_Vector p) const {
        const auto e = lc::test::eventAt(p.x, p.y);
        return catchEntityByEvent(&e, RS2::ResolveNone);
    }
    void hoverAsync(RS_Vector p) {
        deletePreviewAndHighlights(); auto e = lc::test::eventAt(p.x, p.y);
        onMouseMoveEvent(getStatus(), &e); drawPreviewAndHighlights();
    }
    void hover(RS_Vector p) { hoverAsync(p); waitForTrim(); }
protected:
    LC_StoredCacheTrimOptions storedCacheTrimOptions() const override {
        const auto value = options;
        if (onOptionsRead) { auto callback = std::move(onOptionsRead); callback(); }
        return value;
    }
};
class UpdateSourceProbe final : public LC_ActionOffsetCurveUpdateSource {
public:
    using LC_ActionOffsetCurveUpdateSource::LC_ActionOffsetCurveUpdateSource;
    void use(RS_Entity* source) { useSource(source); }
};
template<bool Both> struct Drawing {
    const bool ready = lc::test::application() != nullptr;
    RS_Graphic graphic;
    lc::test::TestGraphicView view;
    Messages context;
    std::unique_ptr<CacheTrim<Both>> action;
    Drawing() {
        graphic.initForNewDocument(); view.setDocument(&graphic); context.setDocumentAndView(&graphic, &view);
        action = std::make_unique<CacheTrim<Both>>(&context);
    }
};
LC_OffsetCurve* addNative(RS_Graphic& graphic, double dx = 0) {
    RS_SplineData data{3, false};
    std::array<RS_Vector, 4> net{{{2, 0}, {2, 9./8}, {9./8, 2}, {0, 2}}};
    for (unsigned q = 0; q < 4; ++q) {
        for (unsigned i = q ? 1 : 0; i < 4; ++i) data.controlPoints.push_back(net[i] + RS_Vector{dx, 0});
        for (auto& p : net) p = {-p.y, p.x};
    }
    for (unsigned q = 0; q <= 4; ++q) for (unsigned i = 0; i < (q == 0 || q == 4 ? 4u : 3u); ++i) data.knotslist.push_back(q);
    data.weights.assign(data.controlPoints.size(), 1); data.m_closedFlag = true;
    RS_Spline cache{&graphic, data}; LC_EllipseOffsetDefinition def;
    def.basis = {{dx, 0}, {1, 0}, 1}; def.distance = 1; def.relTolerance = .01;
    LC_OffsetCheckResult check; auto native = LC_OffsetCurve::adopt(cache, def, .02, &check);
    REQUIRE(check); REQUIRE(native);
    REQUIRE(native->setOwnedExtensions(0x10, {{1000, QStringLiteral("owned trim tail")}}));
    native->setUserDefVar("trim-foreign", "keep"); native->setOwnerLineage(67);
    native->setSourceHandle(101); native->setXDictHandle(102); native->setReactorHandles({103});
    native->setDrwExtData({std::make_shared<DRW_Variant>(1001, std::string("TRIM_FOREIGN")),
        std::make_shared<DRW_Variant>(1000, std::string("keep exactly"))});
    auto* out = native.release(); graphic.addEntity(out); return out;
}
std::array<LC_OffsetCurve*, 2> addTrimmedProducerNatives(RS_Graphic& graphic, bool reverse) {
    const double pi = std::acos(-1.0);
    const RS_EllipseData basis{{0, 0}, {100, 0}, .05, pi / 12, 7 * pi / 4, false};
    const RS_Ellipse source{nullptr, basis};
    auto options = LC_CurveOffset::makeDirectOptions(source, 4, 1e-4);
    options.mode = LC_CurveOffsetMode::Trimmed;
    auto made = LC_CurveOffset::createEntities(source,
        LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 4), options,
        LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(made.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(made.entities.size() == 2);
    std::array<LC_OffsetCurve*, 2> result{};
    for (const auto& entity : made.entities) {
        const auto* spline = dynamic_cast<const RS_Spline*>(entity.get());
        REQUIRE(spline != nullptr);
        auto data = spline->getData();
        REQUIRE_FALSE(data.controlPoints.empty());
        const bool closed = data.controlPoints.front().x == data.controlPoints.back().x &&
                            data.controlPoints.front().y == data.controlPoints.back().y;
        const std::size_t component = closed ? 1 : 0;
        REQUIRE(result[component] == nullptr);
        if (reverse) std::reverse(data.controlPoints.begin(), data.controlPoints.end());
        LC_EllipseOffsetDefinition definition;
        definition.basis = basis; definition.distance = 4; definition.towardCentre = true;
        definition.relTolerance = .01; definition.cacheReversed = reverse;
        RS_Spline candidate{nullptr, data};
        LC_OffsetCheckResult check;
        auto native = LC_OffsetCurve::adopt(candidate, definition, .001, &check);
        CAPTURE(component, reverse, check.reason);
        REQUIRE(check); REQUIRE(native); REQUIRE(native->hasEditableDefinition());
        native->setLayer(graphic.getActiveLayer());
        result[component] = native.release();
        graphic.addEntity(result[component]);
    }
    REQUIRE(result[0] != nullptr); REQUIRE(result[1] != nullptr);
    return result;
}
RS_Vector pickBetweenVerticalContacts(const RS_Spline& spline, double x) {
    double t0 = 0, t1 = 0;
    REQUIRE(spline.getParameterDomain(t0, t1));
    std::vector<double> breaks{t0};
    for (const double knot : spline.getData().knotslist) {
        if (knot > t0 && knot < t1 && knot > breaks.back()) breaks.push_back(knot);
    }
    breaks.push_back(t1);
    std::vector<double> roots;
    for (std::size_t i = 1; i < breaks.size(); ++i) {
        double lo = breaks[i - 1], hi = breaks[i];
        const double xLo = spline.getPointAt(lo).x, xHi = spline.getPointAt(hi).x;
        if ((xLo < x && xHi < x) || (xLo > x && xHi > x) || xLo == x || xHi == x) continue;
        const bool increasing = xLo < xHi;
        for (unsigned step = 0; step < 64; ++step) {
            const double mid = lo + (hi - lo) / 2;
            const double xMid = spline.getPointAt(mid).x;
            if ((xMid < x) == increasing) lo = mid; else hi = mid;
        }
        const double root = lo + (hi - lo) / 2;
        if (roots.empty() || root - roots.back() > 1e-10) roots.push_back(root);
    }
    REQUIRE_FALSE(roots.empty());
    const double pickParameter = roots.size() > 1 ? (roots[0] + roots[1]) / 2 : (t0 + roots[0]) / 2;
    const RS_Vector pick = spline.getPointAt(pickParameter);
    REQUIRE(pick.valid);
    return pick;
}
RS_Line* line(RS_Graphic& g, RS_Vector a = {-3, .3}, RS_Vector b = {3, .3}) {
    auto* e = new RS_Line(&g, a, b); g.addEntity(e); return e;
}
std::vector<RS_Entity*> live(RS_Graphic& g) {
    std::vector<RS_Entity*> out; for (auto* e : g) if (e && !e->isDeleted()) out.push_back(e); return out;
}
inline LC_OffsetCurve* onlyLiveOffset(RS_Graphic& graphic) {
    LC_OffsetCurve* native = nullptr;
    for (auto* entity : live(graphic)) {
        if (entity->rtti() != RS2::EntityOffsetCurve) continue;
        REQUIRE(native == nullptr);
        native = dynamic_cast<LC_OffsetCurve*>(entity);
    }
    REQUIRE(native);
    return native;
}
bool canUndo(RS_Graphic& g) { bool a = false, b = false; g.collectUndoState(a, b); return a; }
void plain(const RS_Entity& e, const LC_OffsetCurve& source) {
    REQUIRE(e.rtti() == RS2::EntitySpline); CHECK(e.getParent() == source.getParent());
    CHECK(e.getPen(false) == source.getPen(false)); CHECK(e.getLayer(false) == source.getLayer(false));
    CHECK(e.getUserDefVar("trim-foreign") == "keep"); CHECK(e.sourceHandle() == 0);
    CHECK(e.xDictHandle() == 0); CHECK(e.reactorHandles().empty()); CHECK(e.ownerLineage() == 0);
    CHECK(e.lineage() != source.lineage());
    const auto parsed = LC_OffsetCurveXData::parseAndStrip(e.getDrwExtData());
    REQUIRE(parsed.remaining); CHECK(parsed.knownCandidates == 0); REQUIRE(e.getDrwExtData().size() == 2);
    REQUIRE(e.getDrwExtData()[1]->type() == DRW_Variant::STRING);
    CHECK(*e.getDrwExtData()[1]->content.s == "keep exactly");
}
}

namespace {
template<bool Both> void removedLimit(bool hover) {
    Drawing<Both> f; auto* source = addNative(f.graphic); auto* target = line(f.graphic);
    f.action->click({2, 0}); REQUIRE(f.action->getStatus() == CacheTrim<Both>::ChooseTrimEntity);
    REQUIRE(f.graphic.removeEntity(source)); // Actually frees the captured native address.
    const auto count = f.graphic.count();
    std::ostringstream before; before << static_cast<const RS_Undo&>(f.graphic);
    if (hover) f.action->hover({0, .3}); else f.action->click({0, .3});
    CHECK_FALSE(target->isDeleted()); CHECK(f.graphic.count() == count); CHECK_FALSE(canUndo(f.graphic));
    CHECK(f.action->getStatus() == CacheTrim<Both>::ChooseLimitEntity); CHECK(f.action->m_preview->isEmpty());
    std::ostringstream after; after << static_cast<const RS_Undo&>(f.graphic); CHECK(after.str() == before.str());
    REQUIRE(f.context.messages.size() == 1); CHECK(f.context.messages.front().contains("stored source"));
}
}

namespace {
std::string trimGeometry(const RS_Entity& entity) {
    std::ostringstream out; out << std::hexfloat << int(entity.rtti()) << ':';
    const auto vector = [&](const RS_Vector& p) { out << p.x << ',' << p.y << ',' << p.z << ';'; };
    if (const auto* spline = dynamic_cast<const RS_Spline*>(&entity)) {
        const auto& d = spline->getData(); out << d.degree << ':' << int(d.type) << ':' << d.m_closedFlag << d.m_periodicFlag;
        for (const auto& p : d.controlPoints) vector(p);
        for (double x : d.knotslist) out << x << ';';
        for (double x : d.weights) out << x << ';';
    } else if (const auto* arc = dynamic_cast<const RS_Arc*>(&entity)) {
        const auto& d = arc->getData(); vector(d.center); out << d.radius << ':' << d.angle1 << ':' << d.angle2 << ':' << d.reversed;
    } else if (const auto* ellipse = dynamic_cast<const RS_Ellipse*>(&entity)) {
        const auto& d = ellipse->getData(); vector(d.center); vector(d.majorP); out << d.ratio << ':' << d.angle1 << ':' << d.angle2 << ':' << d.reversed;
    } else if (const auto* line = dynamic_cast<const RS_Line*>(&entity)) {
        const auto& d = line->getData(); vector(d.startpoint); vector(d.endpoint);
    } else if (const auto* polyline = dynamic_cast<const RS_Polyline*>(&entity)) {
        out << polyline->isClosed() << ':';
        for (const auto* child : *polyline) out << trimGeometry(*child);
    }
    return out.str();
}
bool sameTrimGeometry(const RS_Entity& expected, const RS_Entity& actual) {
    const double scale = std::max({1.0, expected.getLength(), actual.getLength()});
    const double tolerance = 2e-8 * scale;
    const auto ulp = [](double value) {
        double spacing = 0.0;
        for (const double direction : {-INFINITY, INFINITY}) {
            const double adjacent = std::nextafter(value, direction);
            if (std::isfinite(adjacent))
                spacing = std::max(spacing, std::abs(adjacent - value));
        }
        return spacing;
    };
    // DXF readers may round world endpoints by a few ULPs at large origins.
    const auto pointTolerance = [tolerance, &ulp](const RS_Vector& a, const RS_Vector& b) {
        const double coordinateUlp = 4.0 * std::hypot(
            std::max(ulp(a.x), ulp(b.x)), std::max(ulp(a.y), ulp(b.y)));
        return std::max(tolerance, coordinateUlp);
    };
    const auto closePoint = [&pointTolerance](const RS_Vector& a, const RS_Vector& b) {
        return a.distanceTo(b) <= pointTolerance(a, b);
    };
    const double lengthTolerance = std::max(tolerance,
        pointTolerance(expected.getStartpoint(), actual.getStartpoint()) +
        pointTolerance(expected.getEndpoint(), actual.getEndpoint()));
    const bool splineReadAsParabola =
        dynamic_cast<const RS_Spline*>(&expected) &&
        dynamic_cast<const LC_Parabola*>(&actual);
    if ((expected.rtti() != actual.rtti() && !splineReadAsParabola) ||
        (!splineReadAsParabola &&
         std::abs(expected.getLength() - actual.getLength()) > lengthTolerance)) return false;
    if (const auto* line = dynamic_cast<const RS_Line*>(&expected)) {
        const auto* other = dynamic_cast<const RS_Line*>(&actual);
        if (!other) return false;
        const auto& a = line->getData();
        const auto& b = other->getData();
        return (closePoint(a.startpoint, b.startpoint) && closePoint(a.endpoint, b.endpoint)) ||
               (closePoint(a.startpoint, b.endpoint) && closePoint(a.endpoint, b.startpoint));
    }
    if (const auto* polyline = dynamic_cast<const RS_Polyline*>(&expected)) {
        const auto* other = dynamic_cast<const RS_Polyline*>(&actual);
        if (!other || polyline->isClosed() != other->isClosed() || polyline->size() != other->size()) return false;
        for (qsizetype i = 0; i < polyline->size(); ++i) {
            if (!sameTrimGeometry(*polyline->entityAt(i), *other->entityAt(i))) return false;
        }
        return true;
    }
    if (const auto* splinePoints = dynamic_cast<const LC_SplinePoints*>(&expected)) {
        const auto* other = dynamic_cast<const LC_SplinePoints*>(&actual);
        if (!other || splinePoints->isClosed() != other->isClosed() ||
            splinePoints->getSegmentCount() != other->getSegmentCount()) return false;
        const double domain = static_cast<double>(splinePoints->getSegmentCount());
        for (unsigned i = 0; i <= 128; ++i) {
            const double parameter = domain * static_cast<double>(i) / 128.0;
            const auto side = i == 128 ? LC_CurveEvaluationSide::Left
                                       : LC_CurveEvaluationSide::Right;
            LC_CurveJet a, b;
            if (!splinePoints->tryEvaluateJet(parameter, side, a) ||
                !other->tryEvaluateJet(parameter, side, b) ||
                !closePoint(a.point, b.point)) return false;
        }
        return true;
    }
    if (const auto* spline = dynamic_cast<const RS_Spline*>(&expected)) {
        const auto* other = dynamic_cast<const RS_Spline*>(&actual);
        const auto* parabola = dynamic_cast<const LC_Parabola*>(&actual);
        double a0 = 0.0, a1 = 0.0, b0 = 0.0, b1 = 0.0;
        if (!spline->getParameterDomain(a0, a1) || !(a1 > a0)) return false;
        if (other) {
            if (!other->getParameterDomain(b0, b1) || !(b1 > b0)) return false;
        } else if (parabola) {
            if (!((closePoint(spline->getStartpoint(), parabola->getStartpoint()) &&
                   closePoint(spline->getEndpoint(), parabola->getEndpoint())) ||
                  (closePoint(spline->getStartpoint(), parabola->getEndpoint()) &&
                   closePoint(spline->getEndpoint(), parabola->getStartpoint())))) {
                return false;
            }
        } else {
            return false;
        }
        for (unsigned i = 0; i <= 128; ++i) {
            const double fraction = static_cast<double>(i) / 128.0;
            LC_CurveJet a;
            const auto side = i == 128 ? LC_CurveEvaluationSide::Left
                                       : LC_CurveEvaluationSide::Right;
            if (!spline->tryEvaluateJet(a0 + (a1 - a0) * fraction, side, a)) return false;
            if (other) {
                LC_CurveJet b;
                if (!other->tryEvaluateJet(b0 + (b1 - b0) * fraction, side, b) ||
                    !closePoint(a.point, b.point)) return false;
            } else if (parabola) {
                const RS_Vector nearest = parabola->getNearestPointOnEntity(a.point, true);
                if (!closePoint(a.point, nearest)) {
                    return false;
                }
            }
        }
        return true;
    }
    return closePoint(expected.getStartpoint(), actual.getStartpoint()) &&
           closePoint(expected.getEndpoint(), actual.getEndpoint());
}
template <typename ExpectedRange, typename ActualRange>
bool sameTrimGeometrySet(const ExpectedRange& expected, const ActualRange& actual) {
    if (expected.size() != actual.size()) return false;
    std::vector<bool> matched(actual.size(), false);
    for (const auto* entity : expected) {
        std::size_t candidate = 0;
        while (candidate < actual.size() &&
               (matched[candidate] || !sameTrimGeometry(*entity, *actual[candidate]))) {
            ++candidate;
        }
        if (candidate == actual.size()) return false;
        matched[candidate] = true;
    }
    return true;
}
std::vector<std::string> trimPreview(const RS_EntityContainer& container) {
    std::vector<std::string> out;
    for (const auto* e : container) if (e && (e->rtti() == RS2::EntitySpline || e->rtti() == RS2::EntityArc || e->rtti() == RS2::EntityEllipse))
        out.push_back(trimGeometry(*e));
    return out;
}
}

namespace {
RS_Polyline* polylineLimit(RS_Graphic& graphic, bool arc) {
    auto polyline = std::make_unique<RS_Polyline>(&graphic);
    if (arc) { polyline->addVertex({2, 0}, 1); polyline->addVertex({-2, 0}); }
    else { polyline->addVertex({-3, .3}); polyline->addVertex({3, .3}); }
    polyline->calculateBorders(); auto* out = polyline.release(); graphic.addEntity(out); return out;
}
}

namespace {
class LateLimitLine final : public RS_Line {
public:
    explicit LateLimitLine(RS_EntityContainer* parent) : RS_Line(parent, {-3, .3}, {3, .3}) {}
    mutable unsigned startReads = 0;
    mutable std::function<void()> finalRead;
    RS_Vector getStartpoint() const override {
        const auto point = RS_Line::getStartpoint();
        // Initial source stamp, raw line admission, then final source stamp.
        if (++startReads == 3 && finalRead) { auto callback = std::move(finalRead); callback(); }
        return point;
    }
};
}

namespace {
class AllNativeClosureLine final : public RS_Line {
public:
    explicit AllNativeClosureLine(RS_EntityContainer* parent) : RS_Line(parent, {-3, .3}, {3, .3}) {}
    mutable std::size_t startReads = 0;
    std::size_t callbackAt = 0;
    mutable std::function<void()> onFinalRead;
    RS_Vector getStartpoint() const override {
        const auto point = RS_Line::getStartpoint();
        if (++startReads == callbackAt && onFinalRead) {
            auto callback = std::move(onFinalRead); callback();
        }
        return point;
    }
};
LC_TrimResult trimNativeLinePair(Drawing<true>& f, LC_OffsetCurve& native, AllNativeClosureLine& line,
                                bool nativeFirst, LC_DocumentModificationBatch& batch) {
    line.startReads = 0;
    if (nativeFirst) return RS_Modification::trimStoredCache(f.graphic, native, {2, 0}, line, {0, .3}, true, batch);
    return RS_Modification::trimStoredCache(f.graphic, line, {0, .3}, native, {2, 0}, true, batch);
}
std::size_t finalNativeLineStartRead(bool nativeFirst) {
    // An actual unchanged preparation identifies the final endpoint read in
    // each pick order. No injected success or guessed read-count can skip it.
    Drawing<true> f; auto* native = addNative(f.graphic);
    auto* line = new AllNativeClosureLine(&f.graphic); f.graphic.addEntity(line);
    LC_DocumentModificationBatch batch;
    const auto cleanup = qScopeGuard([&] { for (auto* e : std::as_const(batch.entitiesToAdd)) delete e; });
    const auto result = trimNativeLinePair(f, *native, *line, nativeFirst, batch);
    REQUIRE(result.result); REQUIRE(line->startReads >= 3);
    REQUIRE(result.trimmed1); REQUIRE(result.trimmed2);
    CHECK_FALSE(native->isDeleted()); CHECK_FALSE(line->isDeleted()); CHECK_FALSE(canUndo(f.graphic));
    // In this nonconic pair the last root-line start read is the final source
    // stamp, after both output sets have already been fully constructed.
    return line->startReads;
}
}

namespace {
namespace trimWorkerRequest = LC_OffsetWorkerRequest;
struct WorkerTrimBatch {
    LC_DocumentModificationBatch value;
    ~WorkerTrimBatch() { qDeleteAll(value.entitiesToAdd); }
};

std::unique_ptr<LC_OffsetWorkerCompletion> joinedTrimWorker(const trimWorkerRequest::Request& request) {
    REQUIRE(lc::test::application() != nullptr);
    REQUIRE(QFileInfo(LC_OffsetWorkerClient::helperPath()).isExecutable());
    LC_OffsetWorkerClient client;
    std::optional<LC_OffsetWorkerClient::Outcome> outcome;
    REQUIRE(client.submit(request, LC_OffsetWorkerClient::Mode::Commit,
        [&](LC_OffsetWorkerClient::Outcome received) { outcome.emplace(std::move(received)); }));
    QElapsedTimer elapsed; elapsed.start();
    while (!outcome && elapsed.elapsed() < 35000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents);
        if (!outcome) QThread::msleep(1);
    }
    REQUIRE(outcome.has_value());
    INFO("worker status=" << int(outcome->status)
         << " reaped=" << outcome->reaped
         << " exactWorkKnown=" << outcome->exactGeometryWorkKnown
         << " elapsedMs=" << outcome->elapsedMilliseconds
         << " transportBytes=" << outcome->transportWork.payloadBytes
         << " transportItems=" << outcome->transportWork.items
         << " transportDepth=" << outcome->transportWork.deepest
         << " stderr=" << outcome->diagnostics.toStdString());
    REQUIRE(outcome->status == LC_OffsetWorkerClient::Status::Completed);
    REQUIRE(outcome->reaped); REQUIRE(outcome->exactGeometryWorkKnown); REQUIRE(outcome->completed);
    return std::move(outcome->completed);
}

RS_SplineData workerTrimCache(const RS_Entity& source) {
    if (const auto* spline = dynamic_cast<const RS_Spline*>(&source)) return spline->getData();
    REQUIRE(source.rtti() == RS2::EntityLine);
    RS_SplineData data{1, false};
    data.controlPoints = {source.getStartpoint(), source.getEndpoint()};
    data.knotslist = {0, 0, 1, 1}; data.weights = {1, 1};
    return data;
}

trimWorkerRequest::Cutter workerTrimCutter(const RS_Entity& source) {
    if (const auto* circle = dynamic_cast<const RS_Circle*>(&source)) return circle->getData();
    if (const auto* arc = dynamic_cast<const RS_Arc*>(&source)) return arc->getData();
    if (const auto* ellipse = dynamic_cast<const RS_Ellipse*>(&source)) return ellipse->getData();
    if (const auto* spline = dynamic_cast<const RS_Spline*>(&source)) return spline->getData();
    return trimWorkerRequest::Segment{source.getStartpoint(), source.getEndpoint()};
}

trimWorkerRequest::Request cacheTrimJob(RS_Document& document, const RS_Entity& target,
    const RS_Entity& cutter, RS_Vector pick, const LC_OffsetCacheTrim::Limits& limits, qint64 id = 1) {
    trimWorkerRequest::Request request;
    request.token = {id, 3, 17, qint64(document.undoStateEpoch())};
    request.operation = trimWorkerRequest::TrimCache{workerTrimCache(target), workerTrimCutter(cutter), {pick}, limits};
    return request;
}

void sameTrimWork(const LC_OffsetCacheTrim::Work& a, const LC_OffsetCacheTrim::Work& b) {
#define CHECK_TRIM_WORK(f) CHECK(a.f == b.f)
    CHECK_TRIM_WORK(inputSpans); CHECK_TRIM_WORK(inputRecords); CHECK_TRIM_WORK(rootRecords);
    CHECK_TRIM_WORK(kernelItems); CHECK_TRIM_WORK(kernelComparisons);
    CHECK_TRIM_WORK(outputSpans); CHECK_TRIM_WORK(outputControls); CHECK_TRIM_WORK(outputKnots);
    CHECK_TRIM_WORK(failureStage);
#undef CHECK_TRIM_WORK
    const auto& x = a.intersections; const auto& y = b.intersections;
#define CHECK_TRIM_CORE(f) CHECK(x.f == y.f)
    CHECK_TRIM_CORE(candidateBoxPairs); CHECK_TRIM_CORE(refinementBoxPairs); CHECK_TRIM_CORE(certificateBoxPairs);
    CHECK_TRIM_CORE(totalBoxPairs); CHECK_TRIM_CORE(generatedLeaves); CHECK_TRIM_CORE(generatedItems);
    CHECK_TRIM_CORE(orderingComparisons); CHECK_TRIM_CORE(validationSegmentVisits); CHECK_TRIM_CORE(validationNextCalls);
    CHECK_TRIM_CORE(deepestPreparation); CHECK_TRIM_CORE(deepestPairRefinement);
    CHECK_TRIM_CORE(deepestOrderingRefinement); CHECK_TRIM_CORE(deepestRootRefinement);
#undef CHECK_TRIM_CORE
}

std::string workerTrimGeometry(const RS_Entity& entity) {
    if (entity.rtti() != RS2::EntityLine) return trimGeometry(entity);
    std::ostringstream out; out << std::hexfloat;
    const auto a = entity.getStartpoint(), b = entity.getEndpoint();
    out << a.x << ':' << a.y << ':' << a.z << ':' << b.x << ':' << b.y << ':' << b.z;
    return out.str();
}

void sameTrimOutputs(const LC_DocumentModificationBatch& a, const LC_DocumentModificationBatch& b) {
    REQUIRE(a.entitiesToAdd.size() == b.entitiesToAdd.size());
    CHECK(a.entitiesToDelete == b.entitiesToDelete);
    CHECK(a.setActiveLayer == b.setActiveLayer); CHECK(a.setActivePen == b.setActivePen);
    for (qsizetype i = 0; i < a.entitiesToAdd.size(); ++i) {
        const auto* x = a.entitiesToAdd[i]; const auto* y = b.entitiesToAdd[i];
        CHECK(x->rtti() == y->rtti()); CHECK(workerTrimGeometry(*x) == workerTrimGeometry(*y));
        CHECK(x->getPen(false) == y->getPen(false)); CHECK(x->getLayer(false) == y->getLayer(false));
        CHECK(x->getParent() == y->getParent()); CHECK(x->ownerLineage() == 0);
        CHECK(x->lineage() != y->lineage()); CHECK(x->sourceHandle() == 0);
    }
}
}

namespace {
void trimActionWorkerFailure(bool preview, bool timeout) {
    CAPTURE(preview, timeout);
    Drawing<false> f; auto* native = addNative(f.graphic); auto* ordinary = line(f.graphic);
    f.action->click(preview ? RS_Vector{-2.8, .3} : RS_Vector{2, 0});
    auto& worker = LC_ActionModifyTrimTestAccess::worker(*f.action);
    if (timeout) {
        LC_OffsetTrimWorkerTestAccess::deadline(worker, 500);
        LC_OffsetTrimWorkerTestAccess::previewDeadline(worker, 500);
    }
    qint64 childId = 0; bool faultInjected = false;
    LC_OffsetTrimWorkerTestAccess::onStarted(worker, [&](QProcess& process) {
        childId = process.processId();
        if (timeout) {
#ifdef Q_OS_UNIX
            faultInjected = ::kill(static_cast<pid_t>(childId), SIGSTOP) == 0;
#endif
        } else { process.kill(); faultInjected = true; }
    });
    if (preview) f.action->hoverAsync({2, 0}); else f.action->clickAsync({0, .3});
    REQUIRE(f.action->pending());
    int ticks = 0; QTimer heartbeat; QObject::connect(&heartbeat, &QTimer::timeout, [&] { ++ticks; }); heartbeat.start(0);
    f.action->waitForTrim();
    heartbeat.stop(); REQUIRE(childId > 0); REQUIRE(faultInjected);
    if (timeout) CHECK(ticks > 0);
    CHECK_FALSE(native->isDeleted()); CHECK_FALSE(ordinary->isDeleted()); CHECK_FALSE(canUndo(f.graphic));
    if (preview) { CHECK(f.action->m_preview->isEmpty()); CHECK(f.context.messages.isEmpty()); }
    else {
        REQUIRE(f.context.messages.size() == 1);
        CHECK(f.context.messages.front().contains(timeout ? "timed out" : "worker failed"));
    }
    QElapsedTimer elapsed; elapsed.start();
    while (worker.busy() && elapsed.elapsed() < 5000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents); QThread::msleep(1);
    }
    REQUIRE_FALSE(worker.busy());
#ifdef Q_OS_UNIX
    errno = 0;
    CHECK(::kill(static_cast<pid_t>(childId), 0) == -1);
    CHECK(errno == ESRCH);
#endif
    LC_OffsetTrimWorkerTestAccess::deadline(worker, LC_OffsetWorkerClient::Deadlines::commit);
    LC_OffsetTrimWorkerTestAccess::previewDeadline(worker, LC_OffsetWorkerClient::Deadlines::preview);
    if (preview) {
        f.action->hover({2, 0}); CHECK_FALSE(trimPreview(*f.action->m_preview).empty());
        CHECK_FALSE(native->isDeleted()); CHECK_FALSE(canUndo(f.graphic));
    } else {
        f.action->click({0, .3}); REQUIRE(ordinary->isDeleted()); CHECK_FALSE(native->isDeleted());
        REQUIRE(f.graphic.undo()); CHECK_FALSE(ordinary->isDeleted()); CHECK_FALSE(f.graphic.undo());
    }
}
}

namespace {
template<bool Both> void ownTrimUndoCycleRetry() {
    CAPTURE(Both);
    Drawing<Both> f; auto* native = addNative(f.graphic); auto* ordinary = line(f.graphic);
    auto* history = line(f.graphic, {10, 10}, {11, 10});
    { LC_UndoSection cycle(&f.graphic, f.view.getViewPort()); cycle.addUndoable(history); }
    REQUIRE(f.graphic.undo()); // A failed empty own cycle must preserve this real redo tail.
    RS_Selection::selectEntitiesList(&f.graphic, f.view.getViewPort(), {native, ordinary}, true);
    auto nativeBefore = LC_OffsetCurveEditSnapshot::capture(*native); REQUIRE(nativeBefore);
    const auto nativeGeometry = trimGeometry(*native);
    const auto nativeDataStamp = RS_Spline::geometryFingerprint(native->getData());
    const auto nativeId = native->getId(), nativeLineage = native->lineage();
    const auto nativePen = native->getPen(false); auto* nativeLayer = native->getLayer(false);
    const auto nativeDefinition = native->definition(); const auto nativeTolerance = native->checkedWorldTolerance();
    std::vector<unsigned long long> childIdsBefore;
    std::vector<std::pair<RS_Vector, RS_Vector>> childEndsBefore;
    for (const auto* child : *native) {
        childIdsBefore.push_back(child->getId()); childEndsBefore.emplace_back(child->getStartpoint(), child->getEndpoint());
    }
    f.view.getViewPort()->setSize(640, 480); f.view.getViewPort()->setOffsetAndFactor(192, 240, 64);
    f.action->init(0);
    const auto send = [&](QEvent::Type type, RS_Vector point) {
        const QPointF pos(f.view.getViewPort()->toGuiX(point.x), f.view.getViewPort()->toGuiY(point.y));
        QMouseEvent event(type, pos, pos, type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
            type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
        if (type == QEvent::MouseButtonPress) f.action->mousePressEvent(&event);
        else if (type == QEvent::MouseButtonRelease) { f.action->mouseReleaseEvent(&event); f.action->waitForTrim(); }
        else { f.action->mouseMoveEvent(&event); f.action->waitForTrim(); }
    };
    const auto click = [&](RS_Vector point) { send(QEvent::MouseButtonPress, point); send(QEvent::MouseButtonRelease, point); };
    click({2, 0}); REQUIRE(f.action->retainedLimit() == native);
    REQUIRE(f.action->getStatus() == CacheTrim<Both>::ChooseTrimEntity);
    f.action->options.maxOutputEntities = 0;
    const auto beforeEpoch = f.graphic.undoStateEpoch();
    std::ostringstream before; before << static_cast<const RS_Undo&>(f.graphic);
    click({0, .3}); // Refused worker output must not open an undo cycle.
    REQUIRE(f.graphic.undoStateEpoch() == beforeEpoch);
    REQUIRE_FALSE(native->isDeleted()); REQUIRE_FALSE(ordinary->isDeleted());
    CHECK(native->isSelected()); CHECK(ordinary->isSelected()); REQUIRE(nativeBefore->matches(*native));
    REQUIRE(f.action->retainedLimit() == native);
    REQUIRE(f.action->getStatus() == CacheTrim<Both>::ChooseTrimEntity);
    REQUIRE(f.context.messages.size() == 1); CHECK(f.context.messages.front().contains("work or output limit"));
    std::ostringstream refused; refused << static_cast<const RS_Undo&>(f.graphic); CHECK(refused.str() == before.str());
    bool undoAvailable = false, redoAvailable = false; f.graphic.collectUndoState(undoAvailable, redoAvailable);
    CHECK_FALSE(undoAvailable); CHECK(redoAvailable);
    f.action->options = {}; // Retry the same retained limit, without init or selecting it again.
    const bool traceEnabled = qEnvironmentVariableIsSet("LC_OFFSET_TRIM_DIAGNOSTICS");
    PreviewStateSampler previewSampler(LC_ActionModifyTrimTestAccess::worker(*f.action), traceEnabled);
    send(QEvent::MouseMove, {0, .3});
    previewSampler.stop();
    if (traceEnabled)
        qInfo().noquote() << "Trim retry preview both=" << Both << "elapsed=" << previewSampler.elapsed()
                          << "ms; trace:" << previewSampler.describe();
    INFO("preview diagnostic: " << LC_ActionModifyTrimTestAccess::previewDiagnostic(*f.action).toStdString());
    INFO("preview elapsed=" << previewSampler.elapsed() << "ms; state trace: "
         << previewSampler.describe().toStdString());
    REQUIRE_FALSE(f.action->m_preview->isEmpty());
    click({0, .3});
    REQUIRE(ordinary->isDeleted()); CHECK(native->isDeleted() == Both);
    std::vector<RS_Entity*> outputs;
    for (auto* entity : live(f.graphic)) if (entity != native) outputs.push_back(entity);
    REQUIRE_FALSE(outputs.empty());
    for (const auto* entity : outputs) CHECK(entity->rtti() != RS2::EntityOffsetCurve);
    if constexpr (!Both) REQUIRE(nativeBefore->matches(*native));
    f.graphic.collectUndoState(undoAvailable, redoAvailable); CHECK(undoAvailable); CHECK_FALSE(redoAvailable);
    REQUIRE(f.graphic.undo()); CHECK_FALSE(native->isDeleted()); CHECK_FALSE(ordinary->isDeleted());
    for (const auto* entity : outputs) CHECK(entity->isDeleted());
    std::vector<unsigned long long> childIdsAfter;
    for (const auto* child : *native) childIdsAfter.push_back(child->getId());
    INFO("Undo native root ID " << nativeId << " -> " << native->getId());
    REQUIRE_FALSE(childIdsBefore.empty()); REQUIRE_FALSE(childIdsAfter.empty());
    INFO("Undo first display child ID " << childIdsBefore.front() << " -> " << childIdsAfter.front());
    // Undoing deletion calls update(): the root/semantic cache are restored,
    // but a replaced native's temporary display children get fresh identities.
    CHECK((childIdsAfter != childIdsBefore) == Both);
    if constexpr (!Both) REQUIRE(nativeBefore->matches(*native));
    CHECK(native->getId() == nativeId); CHECK(native->lineage() == nativeLineage);
    CHECK(native->getParent() == &f.graphic); CHECK(native->getLayer(false) == nativeLayer); CHECK(native->getPen(false) == nativePen);
    CHECK(trimGeometry(*native) == nativeGeometry);
    CHECK(RS_Spline::geometryFingerprint(native->getData()) == nativeDataStamp); CHECK(native->hasEditableDefinition());
    CHECK(native->checkedWorldTolerance() == nativeTolerance);
    const auto& definitionAfter = native->definition();
    CHECK(definitionAfter.distance == nativeDefinition.distance); CHECK(definitionAfter.towardCentre == nativeDefinition.towardCentre);
    CHECK(definitionAfter.relTolerance == nativeDefinition.relTolerance); CHECK(definitionAfter.cacheReversed == nativeDefinition.cacheReversed);
    const auto& a = definitionAfter.basis; const auto& b = nativeDefinition.basis;
    CHECK(a.center == b.center); CHECK(a.majorP == b.majorP); CHECK(a.ratio == b.ratio);
    CHECK(a.angle1 == b.angle1); CHECK(a.angle2 == b.angle2); CHECK(a.reversed == b.reversed); CHECK(a.isArc == b.isArc);
    CHECK(a.angleDegrees == b.angleDegrees); CHECK(a.startAngleDegrees == b.startAngleDegrees);
    CHECK(a.otherAngleDegrees == b.otherAngleDegrees); CHECK(a.angularLength == b.angularLength);
    CHECK(native->sourceHandle() == 101); CHECK(native->xDictHandle() == 102);
    CHECK(native->reactorHandles() == std::vector<quint32>{103}); CHECK(native->ownerLineage() == 67);
    CHECK(native->getUserDefVar("trim-foreign") == "keep"); CHECK(native->unknownOwnedFlags() == 0x10);
    REQUIRE(native->unknownOwnedTail().size() == 1); CHECK(native->unknownOwnedTail().front().code == 1000);
    CHECK(std::get<QString>(native->unknownOwnedTail().front().value) == QStringLiteral("owned trim tail"));
    REQUIRE(native->count() == childEndsBefore.size()); std::size_t childIndex = 0;
    for (const auto* child : *native) {
        CHECK(child->getParent() == native); CHECK(child->rtti() == RS2::EntityLine);
        CHECK(child->getStartpoint() == childEndsBefore[childIndex].first);
        CHECK(child->getEndpoint() == childEndsBefore[childIndex].second); ++childIndex;
    }
    f.graphic.collectUndoState(undoAvailable, redoAvailable); CHECK_FALSE(undoAvailable); CHECK(redoAvailable);
    REQUIRE(f.graphic.redo()); CHECK(ordinary->isDeleted()); CHECK(native->isDeleted() == Both);
    for (const auto* entity : outputs) CHECK_FALSE(entity->isDeleted());
}
}

namespace {
class TrimCompletionObserver final : public LC_DocumentModificationListener {
public:
    std::function<void()> completed;
    unsigned calls = 0;
    void graphicModified(const RS_Graphic*, bool) override {}
    void undoStateChanged(const RS_Document*, bool undoAvailable, bool) override {
        if (undoAvailable && calls == 0) {
            ++calls; // Arm once before invoking an observer that itself changes undo state.
            completed();
        }
    }
};
}

#endif
