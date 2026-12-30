/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Complete route and topology checks of a stored ellipse offset cache.

#include "lc_ellipseoffsetgeometrydetail.h"
#include "lc_offsetcachecontacts.h"
#include "lc_offsetcontactmatching.h"
#include "lc_offsetpathsearch.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <utility>
#include "rs_spline.h"

using namespace LC_EllipseOffsetGeometry::detail;

namespace LC_EllipseOffsetGeometry {

struct CacheRoutePacket {
    std::vector<CachePathPiece> pieces;
    std::vector<CachePathEndpoint> endpoints;
    std::optional<CachePathCut> cut;
    std::optional<ReferenceTerminal> startTerminal, endTerminal;
    std::vector<CacheContactPort> contactPorts;
    std::vector<CacheContactMatch> contactMatches;
    std::size_t cutIndex = std::size_t(-1);
};
struct CacheStartCutInfo {
    std::size_t routeIndex, axis;
    bool proved = false;
    double score = 0;
    std::size_t packet = std::size_t(-1);
    CacheStartCutExclusion exclusion;
    std::optional<CheckWork> beforeLap;
};

struct CacheTopologyAnalysis::Impl {
    CacheLayoutResult layout;
    std::unique_ptr<const ReferenceComponentAnalysis> reference;
    std::vector<std::size_t> edges;
    std::vector<CachePathJoin> joins;
    std::vector<CachePathPiece> pieces;
    std::vector<CachePathEndpoint> endpoints;
    std::optional<CachePathCut> cut;
    std::optional<ReferenceTerminal> startTerminal, endTerminal;
    std::unique_ptr<CacheContactAnalysis> contacts;
    std::vector<CacheContactPort> contactPorts;
    std::vector<CacheContactMatch> contactMatches;
    std::vector<CacheStartCutAxis> startCutAxes;
    std::vector<CachePathCut> startCuts;
    std::vector<CacheStartCutInfo> startCutInfo;
    std::vector<CacheStartCutRegion> startCutRegions;
    /** All additional full-lap proofs, not only a flag claiming they existed. */
    std::vector<CacheRoutePacket> cutAlternatives;
    CacheTopologySearchStats searchStats;
    bool closed = false;
};

class CacheTopologyBuilder {
public:
    using Reason = LC_OffsetCheckResult::Reason;
    static LC_OffsetCheckResult run(const RS_SplineData& cache, const LC_EllipseOffsetDefinition& definition,
                                    const double tolerance, WorkBudget& budget);

private:
    static constexpr std::size_t none = std::size_t(-1);
    static constexpr unsigned seedRefinements = 48;
    struct Position {
        std::size_t span = 0;
        double parameter = 0;
        unsigned depth = 0;
    };
    struct Section {
        std::size_t edge = none;
        LC_Interval reference;
        bool sourceStart = true, sourceEnd = true;
        unsigned referenceDepth = 0;
        bool startsAtCut = false, endsAtCut = false;
    };
    using Packet = CacheRoutePacket;
    using CutInfo = CacheStartCutInfo;
    struct Cell {
        std::size_t span = none, edge = none;
        LC_Interval candidate, reference;
        unsigned candidateDepth = 0, referenceDepth = 0;
        bool startsAtCut = false, endsAtCut = false;
    };

    CacheTopologyBuilder(WorkBudget& budget, const LC_EllipseOffsetDefinition& definition,
                         const double tolerance, std::unique_ptr<CacheTopologyAnalysis::Impl> data)
        : m_budget{budget}, m_reversed{definition.cacheReversed}, m_circle{definition.basis.ratio == 1},
          m_sourceCentre{definition.basis.center}, m_data{std::move(data)},
          m_reference{*m_data->reference}, m_frame{m_reference.events().providers().frame()} {
        const auto scale = LC_Interval::point(m_frame.scale());
        m_threshold = LC_Interval::point(2) * LC_Interval::point(tolerance) / scale;
        m_distance = LC_Interval::point(definition.distance) / scale;
        m_floor = (LC_Interval::point(definition.distance) -
            LC_Interval::point(2.5) * LC_Interval::point(tolerance)) / scale;
    }
    bool limit() { m_budget.latchLimitExceeded(); return false; }
    bool pair() { return m_budget.consumePairs(1) || limit(); }
    bool ordering(const std::size_t count = 1) { return m_budget.consumeOrderingComparisons(count) || limit(); }
    bool vertices(const std::size_t count) { return m_budget.consumeVertices(count) || limit(); }
    template<typename T> bool room(std::vector<T>& values, const std::size_t count = 1) {
        return (count <= m_budget.remainingVertices() && reserveAdditional(values, count, m_budget)) || limit();
    }
    CacheSpan orientedSpan(const std::size_t span) const {
        return orientedCacheSpan(m_data->layout, span, m_reversed);
    }
    std::size_t rawSpan(const std::size_t span) const {
        return m_reversed ? m_data->layout.spanCount() - 1 - span : span;
    }
    bool cachePoint(const Position& position, RS_Vector& point) {
        if (!pair()) { return false; }
        CurveChordBounds bound;
        if (!boundCacheChord(orientedSpan(position.span), m_frame, position.parameter, position.parameter, bound)) {
            return false;
        }
        point = {middle(bound.startX), middle(bound.startY)};
        return isFinite2D(point);
    }
    bool before(const Position& a, const Position& b) {
        if (!pair()) { return false; }
        return a.span < b.span || (a.span == b.span && a.parameter < b.parameter);
    }
    bool addTransition(const CachePathJoin& join) {
        if (!pair()) { return false; }
        if (join.outgoing >= m_reference.edges().size() ||
            join.from.value >= m_reference.occurrenceIncidence().size() ||
            join.to.value >= m_reference.occurrenceIncidence().size()) { m_invalidGraph = true; return false; }
        const auto& next = m_reference.spans()[m_reference.edges()[join.outgoing].span];
        if (next.start.value != join.to.value) { m_invalidGraph = true; return false; }
        for (std::size_t i = m_offsets.back(); i < m_successors.size(); ++i) {
            if (!pair()) { return false; }
            const auto& old = m_successors[i];
            if (old.outgoing == join.outgoing && old.from.value == join.from.value && old.to.value == join.to.value &&
                old.kind == join.kind && old.pairEvent == join.pairEvent) { return true; }
        }
        if (!room(m_successors) || !vertices(1)) { return false; }
        m_successors.push_back(join);
        return true;
    }
    bool transitions() {
        const auto count = m_reference.edges().size();
        if (count == std::numeric_limits<std::size_t>::max() || !room(m_offsets, count + 1) ||
            !vertices(count + 1)) { return limit(); }
        m_offsets.push_back(0);
        const auto& events = m_reference.events();
        for (std::size_t e = 0; e < count; ++e) {
            if (!pair()) { return false; }
            const auto& span = m_reference.spans()[m_reference.edges()[e].span];
            const auto own = span.end;
            const auto next = m_reference.occurrenceIncidence()[own.value].outgoing;
            if (next != none && !addTransition({CachePathJoinKind::SourceContinuation, e, next, own, own, none})) {
                return false;
            }
            for (std::size_t p = 0; p < events.pairs().size(); ++p) {
                if (!pair()) { return false; }
                const auto& event = events.pairs()[p];
                if (event.first.value != own.value && event.second.value != own.value) { continue; }
                const auto partner = event.first.value == own.value ? event.second : event.first;
                if (events.occurrences()[partner.value].role != ReferenceRole::Own) { continue; }
                const auto outgoing = m_reference.occurrenceIncidence()[partner.value].outgoing;
                if (outgoing != none && !addTransition({CachePathJoinKind::PairEvent, e, outgoing, own, partner, p})) {
                    return false;
                }
            }
            if (events.seam()) {
                if (!pair()) { return false; }
                const auto& seam = *events.seam();
                if (own.value == seam.end.value) {
                    const auto outgoing = m_reference.occurrenceIncidence()[seam.start.value].outgoing;
                    if (outgoing != none && !addTransition({CachePathJoinKind::Seam, e, outgoing, own, seam.start, none})) {
                        return false;
                    }
                }
            }
            m_offsets.push_back(m_successors.size());
        }
        return true;
    }
    bool savePacket(Packet packet) {
        m_successes = std::min<std::size_t>(2, m_successes + 1);
        m_data->searchStats.acceptedRoutes = static_cast<std::uint8_t>(m_successes);
        if (m_successes == 2) { return false; }
        if (!room(m_data->edges, m_route.size()) || !room(m_data->joins, m_routeJoins.size()) ||
            m_route.size() > m_budget.remainingVertices() ||
            m_routeJoins.size() > m_budget.remainingVertices() - m_route.size() ||
            !vertices(m_route.size() + m_routeJoins.size())) { return false; }
        m_data->edges.assign(m_route.begin(), m_route.end());
        m_data->joins.assign(m_routeJoins.begin(), m_routeJoins.end());
        m_data->pieces = std::move(packet.pieces); m_data->endpoints = std::move(packet.endpoints);
        m_data->cut = packet.cut; m_data->startTerminal = packet.startTerminal; m_data->endTerminal = packet.endTerminal;
        m_data->contactPorts = std::move(packet.contactPorts);
        m_data->contactMatches = std::move(packet.contactMatches);
        m_data->searchStats.selectedCut = packet.cutIndex;
        m_data->searchStats.nearestCut = m_nearestCut;
        m_data->startCutAxes = std::move(m_cutAxes);
        m_data->startCuts = std::move(m_cuts);
        m_data->startCutInfo = std::move(m_cutInfo);
        m_data->startCutRegions = std::move(m_cutRegions);
        m_data->cutAlternatives = std::move(m_cutAlternatives);
        return true;
    }
    bool examineRoute() {
        if (!pair()) { return false; }
        ++m_data->searchStats.routes;
        m_cutAxes.clear(); m_cuts.clear(); m_cutInfo.clear(); m_cutRegions.clear(); m_cutAlternatives.clear();
        m_nearestCut = none;
        Packet packet;
        auto reason = Reason::None;
        if (!m_data->closed) {
            const auto section = [&](const std::size_t edge) {
                return Section{edge, m_reference.spans()[m_reference.edges()[edge].span].interior};
            };
            reason = endpoint(section(m_route.front()), true, {0, 0, 0}, packet, false);
            if (reason == Reason::None) {
                reason = endpoint(section(m_route.back()), false, {m_data->layout.spanCount()-1, 1, 0}, packet, false);
            }
        }
        if (reason == Reason::None) { reason = qualifyContacts(); }
        if (reason == Reason::None) { reason = m_data->closed ? proveAllCuts(packet) : proveRoute(packet); }
        if (reason == Reason::None && !m_data->closed && m_data->contacts && m_data->contacts->contactCount() != 0) {
            reason = qualifyContacts(&packet);
        }
        if (m_budget.status() != BudgetStatus::Ok) { return false; }
        if (reason == Reason::LimitExceeded) { return limit(); }
        if (reason == Reason::None) { return savePacket(std::move(packet)); }
        m_unresolved = m_unresolved || reason == Reason::Ambiguous || reason == Reason::ReferenceUnresolved;
        return true;
    }
    bool search() {
        if (!transitions()) { return false; }
        const auto count = m_reference.edges().size();
        std::vector<std::uint8_t> starts, ends;
        if (!m_data->closed) {
            if (count > m_budget.remainingVertices()/2 || !room(starts, count) || !room(ends, count) ||
                !vertices(2*count)) { return limit(); }
            for (std::size_t edge = 0; edge < count; ++edge) {
                if (!pair()) { return false; }
                starts.push_back(m_reference.terminal(edge, ReferenceEdgeSide::Start) != nullptr);
                ends.push_back(m_reference.terminal(edge, ReferenceEdgeSide::End) != nullptr);
            }
        }
        const auto searched = searchOffsetPaths({m_offsets, m_successors, starts, ends, count, m_data->closed},
            m_budget, [&](const OffsetPathRouteView& route) {
                if (route.edges.size() > m_budget.remainingVertices() ||
                    route.joins.size() > m_budget.remainingVertices()-route.edges.size() ||
                    !room(m_route, route.edges.size()) || !room(m_routeJoins, route.joins.size()) ||
                    !vertices(route.edges.size()+route.joins.size())) {
                    limit(); return OffsetPathVisit::Stop;
                }
                m_route.assign(route.edges.begin(), route.edges.end());
                m_routeJoins.assign(route.joins.begin(), route.joins.end());
                return examineRoute() ? OffsetPathVisit::Continue : OffsetPathVisit::Stop;
            });
        m_data->searchStats.memoStates = searched.memoStates;
        m_data->searchStats.memoHits = searched.memoHits;
        return searched.status == OffsetPathSearchStatus::Exhausted;
    }
    Reason proveRoute(Packet& packet, const CachePathCut* forced = nullptr);
    Reason proveAllCuts(Packet& packet);
    Reason proveStartCut(std::size_t cut);
    bool endpointChordsParallel(bool start, std::size_t coefficient);
    bool excludeCircleSupport(std::size_t cut, bool start, std::size_t coefficient);
    bool addCut(const CachePathCut& cut, std::size_t routeIndex, std::size_t axis, std::size_t& index);
    Reason inventoryCuts(std::size_t routeIndex, std::size_t axis);
    bool addCutAxis(double x, double y, bool normalize = true);
    bool nearestReference(const RS_Vector& point, const Section& section, double& parameter);
    bool nearestCandidate(const RS_Vector& localPoint, const Position& from, Position& position);
    Reason matchSection(const Section& section, const Position& from, const Position& to, Packet& packet);
    Reason matchCell(const Cell& cell, Packet& packet);
    Reason endpoint(const Section& section, bool start, const Position& candidate, Packet& packet, bool retain = true);
    Reason separatedPoint(const Position& position);
    Reason qualifyContacts(Packet* packet = nullptr);
    Reason certifyPhaseCut(CachePathCut& cut, double seed, const CacheStartCutAxis& axis, unsigned inheritedDepth);

    WorkBudget& m_budget;
    bool m_reversed;
    bool m_circle;
    RS_Vector m_sourceCentre;
    std::unique_ptr<CacheTopologyAnalysis::Impl> m_data;
    const ReferenceComponentAnalysis& m_reference;
    const ReferenceFrame& m_frame;
    LC_Interval m_threshold, m_distance, m_floor;
    std::vector<std::size_t> m_offsets, m_route;
    std::vector<CachePathJoin> m_successors, m_routeJoins;
    std::vector<std::array<LC_Interval, 2>> m_virtualSplits;
    std::vector<CacheStartCutAxis> m_cutAxes;
    std::vector<CachePathCut> m_cuts;
    std::vector<CutInfo> m_cutInfo;
    std::vector<CacheStartCutRegion> m_cutRegions;
    std::vector<Packet> m_cutAlternatives;
    std::size_t m_nearestCut = none;
    std::size_t m_successes = 0, m_failureSpan = none;
    bool m_unresolved = false, m_invalidGraph = false;
    std::optional<LC_IntersectionStatus> m_contactStatus;
};

bool CacheTopologyBuilder::nearestReference(const RS_Vector& point, const Section& section, double& parameter) {
    const double low = section.reference.lo(), high = section.reference.hi();
    if (!(low < high) || !isFinite2D(point)) { return false; }
    const auto score = [&](const double t, double& value) {
        if (!pair()) { return false; }
        LC_CurveJet jet;
        if (!m_frame.offsetJet(t, jet)) { return false; }
        const double x = jet.point.x - point.x, y = jet.point.y - point.y;
        value = x * x + y * y;
        return std::isfinite(value);
    };
    constexpr unsigned seeds = 32;
    double best = std::numeric_limits<double>::infinity();
    unsigned bestSeed = 0;
    for (unsigned i = 0; i <= seeds; ++i) {
        const double t = i == seeds ? high : low + (high - low) * (double(i) / seeds);
        double value;
        if (!score(t, value)) { return false; }
        if (!ordering()) { return false; }
        if (value < best) { best = value; bestSeed = i; parameter = t; }
    }
    double a = low + (high - low) * (double(bestSeed == 0 ? 0 : bestSeed - 1) / seeds);
    double b = bestSeed == seeds ? high : low + (high - low) * (double(bestSeed + 1) / seeds);
    for (unsigned i = 0; i < seedRefinements; ++i) {
        const double left = a + (b - a) / 3, right = b - (b - a) / 3;
        if (!(a < left && left < right && right < b)) { break; }
        double first, second;
        if (!score(left, first) || !score(right, second)) { return false; }
        if (!ordering(3)) { return false; }
        if (first < best) { best = first; parameter = left; }
        if (second < best) { best = second; parameter = right; }
        if (first < second) { b = right; } else { a = left; }
    }
    // Numerical minimization proposes a cut only. Every accepted subcurve is bounded again.
    return std::isfinite(parameter) && low <= parameter && parameter <= high;
}

bool CacheTopologyBuilder::nearestCandidate(const RS_Vector& point, const Position& from, Position& position) {
    constexpr unsigned seeds = 8;
    const auto count = m_data->layout.spanCount();
    double best = std::numeric_limits<double>::infinity();
    unsigned bestSeed = 0;
    double bestLow = 0;
    const auto score = [&](const std::size_t span, const double u, double& value) {
        RS_Vector candidate;
        if (!cachePoint({span, u, 0}, candidate)) { return false; }
        const double x = candidate.x - point.x, y = candidate.y - point.y;
        value = x * x + y * y;
        return std::isfinite(value);
    };
    for (std::size_t span = from.span; span < count; ++span) {
        if (!pair()) { return false; }
        const double low = span == from.span ? from.parameter : 0;
        for (unsigned i = 0; i <= seeds; ++i) {
            const double u = i == seeds ? 1 : low + (1 - low) * (double(i) / seeds);
            double value;
            if (!score(span, u, value)) { return false; }
            if (!ordering()) { return false; }
            if (value < best) { best = value; position = {span, u, 0}; bestSeed = i; bestLow = low; }
        }
    }
    double a = bestLow + (1 - bestLow) * (double(bestSeed == 0 ? 0 : bestSeed - 1) / seeds);
    double b = bestSeed == seeds ? 1 : bestLow + (1 - bestLow) * (double(bestSeed + 1) / seeds);
    for (unsigned i = 0; i < seedRefinements; ++i) {
        const double left = a + (b - a) / 3, right = b - (b - a) / 3;
        if (!(a < left && left < right && right < b)) { break; }
        double first, second;
        if (!score(position.span, left, first) || !score(position.span, right, second)) { return false; }
        if (!ordering(3)) { return false; }
        if (first < best) { best = first; position.parameter = left; }
        if (second < best) { best = second; position.parameter = right; }
        if (first < second) { b = right; } else { a = left; }
    }
    constexpr double grid = 0x1p20;
    position.parameter = std::round(position.parameter * grid) / grid;
    if (position.span == from.span) { position.parameter = std::max(from.parameter, position.parameter); }
    if (position.parameter == 1 && position.span + 1 < count) { ++position.span; position.parameter = 0; }
    if (position.parameter == 0 || position.parameter == 1) { position.depth = 0; }
    else {
        const auto depth = position.span == from.span ? from.depth : 0;
        if (depth >= m_budget.depthLimit()) { return limit(); }
        position.depth = depth + 1;
    }
    return std::isfinite(best) && position.depth <= m_budget.depthLimit();
}

CacheTopologyBuilder::Reason CacheTopologyBuilder::matchCell(const Cell& root, Packet& packet) {
    std::vector<Cell> pending;
    if (root.candidateDepth > m_budget.depthLimit() ||
        root.referenceDepth > m_budget.depthLimit() - root.candidateDepth) { limit(); return Reason::LimitExceeded; }
    const auto splits = std::min({std::size_t((m_budget.depthLimit() - root.candidateDepth - root.referenceDepth) / 2),
        m_budget.remainingPieces() / 2, m_budget.remainingPairs(),
        m_budget.remainingVertices() == 0 ? 0 : (m_budget.remainingVertices() - 1) / 4});
    if (!room(pending, splits + 1) || !vertices(1)) { return Reason::LimitExceeded; }
    pending.push_back(root);
    const auto span = orientedSpan(root.span);
    while (!pending.empty()) {
        if (!pair()) { return Reason::LimitExceeded; }
        const auto cell = pending.back(); pending.pop_back();
        if (!m_budget.checkDepth(cell.candidateDepth, cell.referenceDepth)) { return Reason::LimitExceeded; }
        auto proof = proveCachePair(span, m_frame, cell.candidate, cell.reference,
            CacheWitnessKind::Interior, {}, {}, LC_Interval::point(0), m_threshold, m_distance, m_floor);
        if (proof.disposition == CachePairDisposition::Invalid || proof.disposition == CachePairDisposition::Separated) {
            return Reason::Ambiguous;
        }
        if (cell.startsAtCut || cell.endsAtCut) {
            if ((cell.startsAtCut && cell.endsAtCut) || !packet.cut || packet.cut->transition ||
                packet.cut->edge != cell.edge || !pair()) {
                return Reason::Ambiguous;
            }
            LC_CurveJetBounds cut;
            const auto& root = packet.cut->referenceParameter;
            if (!m_frame.boundOffsetJet(root.lo(), root.hi(), cut)) { return Reason::Ambiguous; }
            // The actual endpoint is a unique root inside this box. The extra
            // diameter bounds Hausdorff distance from the enclosing curve to ANY
            // actual root-bounded subcurve, not just to the larger enclosing set.
            proof.geometryError = proof.geometryError + packet.cut->referenceImageDiameter;
            proof.clearance = m_distance - proof.geometryError;
            if (!finiteInterval(proof.geometryError) || !finiteInterval(proof.clearance)) { return Reason::Ambiguous; }
            proof.disposition = proof.geometryError.hi() <= m_threshold.lo() && proof.clearance.lo() >= m_floor.hi()
                ? CachePairDisposition::Within : CachePairDisposition::Refine;
            if (cell.startsAtCut) { proof.reference.startX = cut.x; proof.reference.startY = cut.y; }
            if (cell.endsAtCut) { proof.reference.endX = cut.x; proof.reference.endY = cut.y; }
        }
        const auto endpointError = [](const LC_Interval& ax, const LC_Interval& ay,
                                      const LC_Interval& bx, const LC_Interval& by) {
            return sqrt(sqr(ax - bx) + sqr(ay - by));
        };
        if (!pair()) { return Reason::LimitExceeded; }
        const auto startError = endpointError(proof.candidate.startX, proof.candidate.startY,
            proof.reference.startX, proof.reference.startY);
        const auto endError = endpointError(proof.candidate.endX, proof.candidate.endY,
            proof.reference.endX, proof.reference.endY);
        if (!finiteInterval(startError) || !finiteInterval(endError)) { return Reason::Ambiguous; }
        const auto axisX = LC_Interval::point(middle(proof.candidate.endX) - middle(proof.candidate.startX));
        const auto axisY = LC_Interval::point(middle(proof.candidate.endY) - middle(proof.candidate.startY));
        const auto length = sqr(axisX) + sqr(axisY);
        bool candidateForward = false, referenceForward = false;
        if (finiteInterval(length) && length.lo() > 0) {
            if (!pair()) { return Reason::LimitExceeded; }
            std::array<CacheBezierPoint, 4> derivatives;
            std::size_t degree = 0;
            if (!boundCacheDerivativeControls(span, m_frame, cell.candidate.lo(), cell.candidate.hi(), derivatives, degree)) {
                return Reason::Ambiguous;
            }
            bool nonnegative = true, positive = false;
            for (std::size_t i = 0; i <= degree; ++i) {
                const bool zero = derivatives[i].x.lo() == 0 && derivatives[i].x.hi() == 0 &&
                    derivatives[i].y.lo() == 0 && derivatives[i].y.hi() == 0;
                const auto value = zero ? LC_Interval::point(0) : derivatives[i].x * axisX + derivatives[i].y * axisY;
                if (!finiteInterval(value)) { return Reason::Ambiguous; }
                nonnegative = nonnegative && value.lo() >= 0; positive = positive || value.lo() > 0;
            }
            candidateForward = nonnegative && positive;
            if (!pair()) { return Reason::LimitExceeded; }
            LC_Interval projection;
            if (!m_reference.events().providers().boundOwnProjectedDerivative(
                cell.reference.lo(), cell.reference.hi(), axisX, axisY, projection)) {
                return Reason::Ambiguous;
            }
            const auto first = proof.reference.startX * axisX + proof.reference.startY * axisY;
            const auto last = proof.reference.endX * axisX + proof.reference.endY * axisY;
            referenceForward = finiteInterval(projection) && finiteInterval(first) && finiteInterval(last) &&
                projection.lo() >= 0 && last.lo() > first.hi();
        }
        if (proof.disposition == CachePairDisposition::Within && startError.hi() <= m_threshold.lo() &&
            endError.hi() <= m_threshold.lo() && candidateForward && referenceForward) {
            if (!room(packet.pieces) || !vertices(1)) { return Reason::LimitExceeded; }
            packet.pieces.push_back({rawSpan(cell.span), cell.span, cell.edge, cell.candidate, cell.reference,
                cell.candidateDepth, cell.referenceDepth, proof.geometryError, proof.clearance, cell.startsAtCut, cell.endsAtCut});
            continue;
        }
        if (cell.candidateDepth > m_budget.depthLimit() ||
            cell.referenceDepth > m_budget.depthLimit() - cell.candidateDepth ||
            m_budget.depthLimit() - cell.candidateDepth - cell.referenceDepth < 2) {
            limit(); return Reason::LimitExceeded;
        }
        const double candidateMid = middle(cell.candidate);
        double referenceMid = middle(cell.reference);
        if (!(cell.candidate.lo() < candidateMid && candidateMid < cell.candidate.hi()) ||
            !(cell.reference.lo() < referenceMid && referenceMid < cell.reference.hi())) { return Reason::Ambiguous; }
        RS_Vector point;
        if (!cachePoint({cell.span, candidateMid, cell.candidateDepth}, point) ||
            !nearestReference(point, {cell.edge, cell.reference, false, false}, referenceMid)) { return Reason::Ambiguous; }
        const auto safeLow = cell.startsAtCut ? packet.cut->referenceParameter.hi() : cell.reference.lo();
        const auto safeHigh = cell.endsAtCut ? packet.cut->referenceParameter.lo() : cell.reference.hi();
        if (!(safeLow < safeHigh)) { return Reason::Ambiguous; }
        if (!ordering(2)) { return Reason::LimitExceeded; }
        // A radial nearest-point map can be constant on a whole cache segment.
        // Keep the proposed split away from either end; both children still
        // require independent distance, order and strict-progress proofs.
        const double margin = (safeHigh-safeLow)/16;
        if (!(safeLow+margin < referenceMid && referenceMid < safeHigh-margin)) {
            referenceMid = safeLow + (safeHigh-safeLow)/2;
        }
        if (!(safeLow < referenceMid && referenceMid < safeHigh)) { return Reason::Ambiguous; }
        if (pending.size() > pending.max_size() - 2 || pending.size() + 2 > pending.capacity() ||
            !m_budget.adoptWork({2, 4, 0, 0, 0})) { limit(); return Reason::LimitExceeded; }
        Cell left = cell, right = cell;
        left.candidate = LC_Interval::hull(cell.candidate.lo(), candidateMid);
        right.candidate = LC_Interval::hull(candidateMid, cell.candidate.hi());
        left.reference = LC_Interval::hull(cell.reference.lo(), referenceMid);
        right.reference = LC_Interval::hull(referenceMid, cell.reference.hi());
        left.endsAtCut = false; right.startsAtCut = false;
        ++left.candidateDepth; ++right.candidateDepth; ++left.referenceDepth; ++right.referenceDepth;
        pending.push_back(right); pending.push_back(left);
    }
    return Reason::None;
}

CacheTopologyBuilder::Reason CacheTopologyBuilder::endpoint(const Section& section, const bool start,
                                                            const Position& candidate, Packet& packet, const bool retain) {
    if ((start && !section.sourceStart) || (!start && !section.sourceEnd)) { return Reason::None; }
    const auto& edge = m_reference.edges()[section.edge];
    const auto& span = m_reference.spans()[edge.span];
    const auto occurrence = start ? span.start : span.end;
    const auto node = start ? edge.start : edge.end;
    const ReferenceFringe* fringe = nullptr;
    for (const auto& item : m_reference.fringes()) {
        if (!pair()) { return Reason::LimitExceeded; }
        if (item.occurrence.value != occurrence.value) { continue; }
        if (fringe) { return Reason::ReferenceUnresolved; }
        fringe = &item;
    }
    if (!fringe) { return Reason::ReferenceUnresolved; }
    auto position = candidate;
    if (!start && position.parameter == 0 && position.span != 0) { --position.span; position.parameter = 1; }
    const auto& point = m_reference.events().nodes()[node.value];
    if (!pair()) { return Reason::LimitExceeded; }
    const auto error = sqrt(sqr(fringe->localX - point.localX) + sqr(fringe->localY - point.localY));
    if (!finiteInterval(error)) { return Reason::Ambiguous; }
    const auto proof = proveCachePair(orientedSpan(position.span), m_frame, LC_Interval::point(position.parameter),
        fringe->parameter, start ? CacheWitnessKind::StartFringe : CacheWitnessKind::EndFringe,
        point.localX, point.localY, LC_Interval::hull(0, error.hi()), m_threshold, m_distance, m_floor);
    if (proof.disposition != CachePairDisposition::Within) {
        if (m_failureSpan == none) { m_failureSpan = rawSpan(position.span); }
        const bool fixedEnd = (candidate.span == 0 && candidate.parameter == 0) ||
            (candidate.span + 1 == m_data->layout.spanCount() && candidate.parameter == 1);
        return fixedEnd && proof.disposition == CachePairDisposition::Separated ? Reason::Topology : Reason::Ambiguous;
    }
    if (!retain) { return Reason::None; }
    if (!room(packet.endpoints) || !vertices(1)) { return Reason::LimitExceeded; }
    packet.endpoints.push_back({section.edge, rawSpan(position.span), start ? ReferenceEdgeSide::Start : ReferenceEdgeSide::End,
        occurrence, node, position.parameter, proof.geometryError, proof.clearance});
    return Reason::None;
}

CacheTopologyBuilder::Reason CacheTopologyBuilder::matchSection(const Section& section, const Position& from,
                                                                const Position& to, Packet& packet) {
    auto reason = endpoint(section, true, from, packet);
    if (reason != Reason::None) { return reason; }
    std::vector<Cell> roots;
    if (to.span < from.span || !room(roots, to.span - from.span + 1)) { return Reason::LimitExceeded; }
    double reference = section.reference.lo();
    for (std::size_t span = from.span; span <= to.span; ++span) {
        if (!pair()) { return Reason::LimitExceeded; }
        const double low = span == from.span ? from.parameter : 0;
        const double high = span == to.span ? to.parameter : 1;
        if (low == high) { continue; }
        if (!(low < high)) { return Reason::Ambiguous; }
        const bool last = span == to.span || (span + 1 == to.span && to.parameter == 0);
        double end = section.reference.hi();
        if (!last) {
            RS_Vector point;
            if (!cachePoint({span, high, 0}, point) ||
                !nearestReference(point, {section.edge, LC_Interval::hull(reference, section.reference.hi()), false, false}, end)) {
                return Reason::Ambiguous;
            }
            // A nearest seed at a line-chord extremum can round across the
            // forward boundary. Move only the REFERENCE proposal, checking both
            // incident finite line axes. The actual cells are still reproved.
            const auto incoming = orientedSpan(span), outgoing = orientedSpan(span+1);
            if (incoming.degree == 1 && outgoing.degree == 1) {
                std::array<RS_Vector,2> axes;
                bool usable = true;
                for (unsigned side = 0; side < 2; ++side) {
                    if (!pair() || !ordering(4)) { return Reason::LimitExceeded; }
                    CurveChordBounds chord;
                    const double a = side == 0 ? low : 0;
                    const double b = side == 0 ? high : (span+1 == to.span ? to.parameter : 1);
                    if (!boundCacheChord(side == 0 ? incoming : outgoing,m_frame,a,b,chord)) {
                        usable = false; break;
                    }
                    axes[side] = {middle(chord.endX)-middle(chord.startX),
                                  middle(chord.endY)-middle(chord.startY)};
                    if (!isFinite2D(axes[side]) || (axes[side].x == 0 && axes[side].y == 0)) {
                        usable = false; break;
                    }
                }
                if (usable) {
                    if ((section.startsAtCut || section.endsAtCut) && !packet.cut) { return Reason::Ambiguous; }
                    const double safeLow = section.startsAtCut && span == from.span
                        ? std::max(reference,packet.cut->referenceParameter.hi()) : reference;
                    const double safeHigh = section.endsAtCut
                        ? packet.cut->referenceParameter.lo() : section.reference.hi();
                    const auto forwardAt = [&](const double parameter, const double margin) {
                        if (!ordering(4)) { return false; }
                        if (!(safeLow < parameter && parameter < safeHigh)) { return false; }
                        for (unsigned side = 0; side < 2; ++side) {
                            if (!pair() || !ordering(4)) { return false; }
                            const auto& axis = axes[side];
                            const double a = side == 0 ? std::max(safeLow,parameter-margin) : parameter;
                            const double b = side == 0 ? parameter : std::min(safeHigh,parameter+margin);
                            LC_Interval projection;
                            if (!m_reference.events().providers().boundOwnProjectedDerivative(a,b,
                                LC_Interval::point(axis.x),LC_Interval::point(axis.y),projection) ||
                                !finiteInterval(projection) || !(projection.lo() > 0)) { return false; }
                        }
                        return true;
                    };
                    // This fixed chart fraction schedules a finite cell; it is
                    // not a distance tolerance or a substitute for its proof.
                    const double margin = (safeHigh-safeLow)/1024;
                    if (!forwardAt(end,margin)) {
                        if (m_budget.status() != BudgetStatus::Ok) { return Reason::LimitExceeded; }
                        const double seed = end;
                        if (!ordering(4)) { return Reason::LimitExceeded; }
                        const double step = std::max({seed-std::nextafter(seed,safeLow),
                            std::nextafter(seed,safeHigh)-seed,margin});
                        double left = seed-step, right = seed+step;
                        bool found = false;
                        // Reuse the existing finite numerical-refinement count;
                        // all trials spend the caller's pair/ordering ledgers.
                        for (unsigned attempt = 0; attempt < seedRefinements; ++attempt) {
                            if (!ordering(2)) { return Reason::LimitExceeded; }
                            if (!(safeLow < left && left < seed) && !(seed < right && right < safeHigh)) { break; }
                            for (const double proposal : {left,right}) {
                                if (forwardAt(proposal,margin)) { end = proposal; found = true; break; }
                                if (m_budget.status() != BudgetStatus::Ok) { return Reason::LimitExceeded; }
                            }
                            if (found) { break; }
                            left = seed-2*(seed-left); right = seed+2*(right-seed);
                        }
                        // No certified schedule is not a negative certificate.
                        // Keep the original seed and let the normal matcher decide.
                    }
                }
            }
        }
        if (!(reference < end)) { return Reason::Ambiguous; }
        const auto depth = std::max(span == from.span ? from.depth : 0, span == to.span ? to.depth : 0);
        if (!vertices(1)) { return Reason::LimitExceeded; }
        roots.push_back({span, section.edge, LC_Interval::hull(low, high), LC_Interval::hull(reference, end), depth, 0});
        reference = end;
    }
    if (roots.empty() || reference != section.reference.hi()) { return Reason::Topology; }
    roots.front().startsAtCut = section.startsAtCut;
    roots.back().endsAtCut = section.endsAtCut;
    if (section.startsAtCut && roots.front().reference.hi() <= packet.cut->referenceParameter.hi()) { return Reason::Ambiguous; }
    if (section.endsAtCut && roots.back().reference.lo() >= packet.cut->referenceParameter.lo()) { return Reason::Ambiguous; }
    struct Partition { std::size_t begin, end; unsigned depth; };
    std::vector<Partition> pending;
    if (!reserveProofQueue(pending, 0, section.referenceDepth, m_budget) || !vertices(1)) {
        return Reason::LimitExceeded;
    }
    pending.push_back({0, roots.size(), section.referenceDepth});
    while (!pending.empty()) {
        if (!pair()) { return Reason::LimitExceeded; }
        const auto range = pending.back(); pending.pop_back();
        unsigned candidateDepth = 0;
        for (std::size_t i = range.begin; i < range.end; ++i) {
            if (!pair()) { return Reason::LimitExceeded; }
            candidateDepth = std::max(candidateDepth, roots[i].candidateDepth);
        }
        if (!m_budget.checkDepth(candidateDepth, range.depth)) { return Reason::LimitExceeded; }
        if (range.end - range.begin == 1) { roots[range.begin].referenceDepth = range.depth; continue; }
        if (range.depth >= m_budget.depthLimit() || pending.size() > pending.max_size() - 2 ||
            pending.size() + 2 > pending.capacity() || !m_budget.admitSubdivision(SubdivisionKind::Proof)) {
            limit(); return Reason::LimitExceeded;
        }
        const auto mid = range.begin + (range.end - range.begin) / 2;
        pending.push_back({mid, range.end, range.depth + 1});
        pending.push_back({range.begin, mid, range.depth + 1});
    }
    for (const auto& root : roots) {
        if (!pair()) { return Reason::LimitExceeded; }
        reason = matchCell(root, packet);
        if (reason != Reason::None) {
            if (m_failureSpan == none) { m_failureSpan = rawSpan(root.span); }
            return reason;
        }
    }
    return endpoint(section, false, to, packet);
}

CacheTopologyBuilder::Reason CacheTopologyBuilder::separatedPoint(const Position& position) {
    if (!pair()) { return Reason::LimitExceeded; }
    CurveChordBounds candidate;
    if (!boundCacheChord(orientedSpan(position.span), m_frame, position.parameter, position.parameter, candidate)) {
        return Reason::Ambiguous;
    }
    const RS_Vector point{middle(candidate.startX), middle(candidate.startY)};
    struct Probe { LC_Interval parameter; unsigned depth; };
    for (std::size_t e = 0; e < m_reference.edges().size(); ++e) {
        if (!pair()) { return Reason::LimitExceeded; }
        const auto& span = m_reference.spans()[m_reference.edges()[e].span];
        double seed = middle(span.interior);
        if (!nearestReference(point, {e, span.interior}, seed)) { return Reason::Ambiguous; }
        LC_CurveJetBounds near;
        if (!pair()) { return Reason::LimitExceeded; }
        if (!m_frame.boundOffsetJet(seed, seed, near)) { return Reason::Ambiguous; }
        const auto upper = sqrt(sqr(candidate.startX - near.x) + sqr(candidate.startY - near.y));
        if (!finiteInterval(upper)) { return Reason::Ambiguous; }
        if (upper.hi() <= m_threshold.lo()) { return Reason::None; }
        std::vector<Probe> pending;
        if (!reserveProofQueue(pending, position.depth, 0, m_budget) || !vertices(1)) { return Reason::LimitExceeded; }
        const auto& occurrences = m_reference.events().occurrences();
        // This is a superset of the visible edge, including both full root enclosures.
        pending.push_back({LC_Interval::hull(occurrences[span.start.value].parameter.lo(),
            occurrences[span.end.value].parameter.hi()), 0});
        while (!pending.empty()) {
            if (!pair()) { return Reason::LimitExceeded; }
            const auto probe = pending.back(); pending.pop_back();
            if (!m_budget.checkDepth(position.depth, probe.depth)) { return Reason::LimitExceeded; }
            LC_CurveJetBounds reference;
            LC_Interval lower;
            if (!m_frame.boundOffsetJet(probe.parameter.lo(), probe.parameter.hi(), reference) ||
                !boxDistance(candidate.startX, candidate.startY, reference.x, reference.y, lower)) {
                return Reason::Ambiguous;
            }
            if (lower.lo() > m_threshold.hi()) { continue; }
            // A negative probe may remain inconclusive; it is never a mandatory acceptance gate.
            if (probe.depth >= m_budget.depthLimit() - position.depth) { return Reason::Ambiguous; }
            const double mid = middle(probe.parameter);
            if (!(probe.parameter.lo() < mid && mid < probe.parameter.hi())) { return Reason::Ambiguous; }
            if (pending.size() > pending.max_size() - 2 || pending.size() + 2 > pending.capacity() ||
                !m_budget.admitSubdivision(SubdivisionKind::Proof)) { limit(); return Reason::LimitExceeded; }
            pending.push_back({LC_Interval::hull(mid, probe.parameter.hi()), probe.depth + 1});
            pending.push_back({LC_Interval::hull(probe.parameter.lo(), mid), probe.depth + 1});
        }
    }
    if (m_failureSpan == none) { m_failureSpan = rawSpan(position.span); }
    return Reason::OffCurve;
}

CacheTopologyBuilder::Reason CacheTopologyBuilder::proveRoute(Packet& packet, const CachePathCut* forced) {
    if (m_route.empty()) { return Reason::Topology; }
    std::vector<Section> sections;
    if (m_route.size() == std::numeric_limits<std::size_t>::max() || !room(sections, m_route.size() + 1)) {
        return Reason::LimitExceeded;
    }
    const auto append = [&](const std::size_t index, const LC_Interval& parameter, const bool start,
                             const bool end, const unsigned depth, const bool startsAtCut = false,
                             const bool endsAtCut = false) {
        if (!vertices(1)) { return false; }
        sections.push_back({m_route[index], parameter, start, end, depth, startsAtCut, endsAtCut});
        return true;
    };
    const auto referenceSpan = [&](const std::size_t index) -> const ReferenceSpan& {
        return m_reference.spans()[m_reference.edges()[m_route[index]].span];
    };
    if (!m_data->closed) {
        for (std::size_t i = 0; i < m_route.size(); ++i) {
            if (!pair() || !append(i, referenceSpan(i).interior, true, true, 0)) { return Reason::LimitExceeded; }
        }
        const auto* start = m_reference.terminal(m_route.front(), ReferenceEdgeSide::Start);
        const auto* end = m_reference.terminal(m_route.back(), ReferenceEdgeSide::End);
        if (!start || !end) { return Reason::Topology; }
        if (!vertices(2)) { return Reason::LimitExceeded; }
        packet.startTerminal = *start; packet.endTerminal = *end;
    } else {
        if (!forced) { return Reason::Ambiguous; }
        std::size_t index = none;
        for (std::size_t i = 0; i < m_route.size(); ++i) {
            if (!pair()) { return Reason::LimitExceeded; }
            if (m_route[i] == forced->edge) { index = i; break; }
        }
        if (index == none) { return Reason::Topology; }
        const bool atNode = forced->transition.has_value();
        const auto& cutSpan = referenceSpan(index);
        const auto& cut = *forced;
        if (!atNode) {
            if (cut.referenceDepth >= m_budget.depthLimit()) { limit(); return Reason::LimitExceeded; }
            if (!room(m_virtualSplits) || !m_budget.admitSubdivision(SubdivisionKind::Proof)) { return Reason::LimitExceeded; }
            m_virtualSplits.push_back({{LC_Interval::hull(cutSpan.interior.lo(), cut.referenceParameter.hi()),
                LC_Interval::hull(cut.referenceParameter.lo(), cutSpan.interior.hi())}});
        }
        if (!vertices(1)) { return Reason::LimitExceeded; }
        packet.cut = cut;
        if (!atNode && !append(index, LC_Interval::hull(cut.referenceParameter.lo(), cutSpan.interior.hi()),
                               false, true, cut.referenceDepth + 1, true, false)) {
            return Reason::LimitExceeded;
        }
        for (std::size_t offset = 0; offset < m_route.size(); ++offset) {
            if (!pair()) { return Reason::LimitExceeded; }
            const auto i = offset < m_route.size() - index ? index + offset : offset - (m_route.size() - index);
            if (!atNode && i == index) { continue; }
            if (!append(i, referenceSpan(i).interior, true, true, 0)) { return Reason::LimitExceeded; }
        }
        if (!atNode && !append(index, LC_Interval::hull(cutSpan.interior.lo(), cut.referenceParameter.hi()),
                               true, false, cut.referenceDepth + 1, false, true)) {
            return Reason::LimitExceeded;
        }
    }
    Position from{0, 0, 0};
    for (std::size_t i = 0; i < sections.size(); ++i) {
        if (!pair()) { return Reason::LimitExceeded; }
        Position to{m_data->layout.spanCount() - 1, 1, 0};
        if (i + 1 != sections.size()) {
            const auto& edge = m_reference.edges()[sections[i].edge];
            const auto& point = m_reference.events().nodes()[edge.end.value];
            if (!nearestCandidate({middle(point.localX), middle(point.localY)}, from, to)) { return Reason::Ambiguous; }
        }
        const bool closedEndpoint = forced && !forced->transition && sections[i].startsAtCut &&
            i + 1 != sections.size() && to.span + 1 == m_data->layout.spanCount() && to.parameter == 1;
        if (!before(from, to) || closedEndpoint) {
            if (m_budget.status() != BudgetStatus::Ok) { return Reason::LimitExceeded; }
            if (!forced || forced->transition || !sections[i].startsAtCut ||
                (!closedEndpoint && (to.span != from.span || to.parameter != from.parameter))) {
                return Reason::Ambiguous;
            }
            // A nearest seam point can be either copy of the closed endpoint,
            // leaving no candidate domain on one side. Try ONE tail midpoint;
            // this is only a proposal, never a substitute for the pair proof.
            if (!pair()) { return Reason::LimitExceeded; }
            if (from.depth >= m_budget.depthLimit()) { limit(); return Reason::LimitExceeded; }
            const double midpoint = from.parameter + (1 - from.parameter) / 2;
            if (!(from.parameter < midpoint && midpoint < 1)) { return Reason::Ambiguous; }
            to = {from.span, midpoint, from.depth + 1};
        }
        if (to.parameter != 0 && to.parameter != 1) {
            if (!room(m_virtualSplits) || !m_budget.adoptWork({2, 2, 0, 0, 0})) { return Reason::LimitExceeded; }
            m_virtualSplits.push_back({{LC_Interval::hull(to.span == from.span ? from.parameter : 0, to.parameter),
                LC_Interval::hull(to.parameter, 1)}});
        }
        const auto reason = matchSection(sections[i], from, to, packet);
        if (reason != Reason::None) { return reason; }
        from = to;
    }
    return Reason::None;
}

CacheTopologyBuilder::Reason CacheTopologyBuilder::certifyPhaseCut(CachePathCut& cut, const double seed,
        const CacheStartCutAxis& axis, const unsigned inheritedDepth) {
    const auto& span = m_reference.spans()[m_reference.edges()[cut.edge].span];
    if (!pair()) { return Reason::LimitExceeded; }
    CurveChordBounds candidate;
    if (!boundCacheChord(orientedSpan(0), m_frame, 0, 0, candidate)) { return Reason::Ambiguous; }
    cut.axisX = axis.x; cut.axisY = axis.y;
    const auto valueAt = [&](const double parameter, LC_Interval& value) {
        if (!pair()) { return false; }
        LC_CurveJetBounds point;
        if (!m_frame.boundOffsetJet(parameter, parameter, point)) { return false; }
        value = (point.x - candidate.startX) * cut.axisX + (point.y - candidate.startY) * cut.axisY;
        return finiteInterval(value);
    };
    const double halfWidth = (span.interior.hi() - span.interior.lo()) / 64;
    LC_Interval root = LC_Interval::hull(std::max(span.interior.lo(), seed - halfWidth),
        std::min(span.interior.hi(), seed + halfWidth));
    if (!(root.lo() < seed && seed < root.hi())) { return Reason::Ambiguous; }
    if (!vertices(1)) { return Reason::LimitExceeded; }
    if (!valueAt(root.lo(), cut.firstSign) || !valueAt(root.hi(), cut.lastSign) ||
        !(cut.firstSign.hi() < 0 && cut.lastSign.lo() > 0)) { return Reason::Ambiguous; }
    if (!pair()) { return Reason::LimitExceeded; }
    LC_CurveJetBounds bracket;
    if (!m_frame.boundOffsetJet(root.lo(), root.hi(), bracket)) { return Reason::Ambiguous; }
    cut.derivativeProjection = bracket.dx * cut.axisX + bracket.dy * cut.axisY;
    if (!finiteInterval(cut.derivativeProjection) || !(cut.derivativeProjection.lo() > 0)) { return Reason::Ambiguous; }
    cut.proofParameter = root;
    unsigned depth = inheritedDepth;
    for (;;) {
        if (!m_budget.checkDepth(0, depth) || !pair()) { return Reason::LimitExceeded; }
        LC_CurveJetBounds bound;
        if (!m_frame.boundOffsetJet(root.lo(), root.hi(), bound)) { return Reason::Ambiguous; }
        const auto error = sqrt(sqr(bound.x - candidate.startX) + sqr(bound.y - candidate.startY));
        const auto width = sqrt(sqr(LC_Interval::point(bound.x.hi()) - LC_Interval::point(bound.x.lo())) +
            sqr(LC_Interval::point(bound.y.hi()) - LC_Interval::point(bound.y.lo())));
        const auto clearance = m_distance - error;
        if (!finiteInterval(error) || !finiteInterval(width) || !finiteInterval(clearance)) { return Reason::Ambiguous; }
        // Inventory root existence/uniqueness separately from compatibility with
        // this cache. Even a nearer, certified-but-incompatible cut must not hide
        // another cut. Only a later complete one-lap proof can admit a route.
        if (width.hi() <= m_threshold.lo() / 32 || error.lo() > m_threshold.hi()) {
            cut.referenceParameter = cut.closingReferenceParameter = root;
            cut.geometryError = error; cut.clearanceLowerBound = clearance; cut.referenceDepth = depth;
            cut.referenceImageDiameter = width;
            break;
        }
        if (depth >= m_budget.depthLimit()) { limit(); return Reason::LimitExceeded; }
        const double mid = middle(root);
        LC_Interval value;
        if (!valueAt(mid, value)) { return Reason::Ambiguous; }
        const auto derivative = bound.dx * cut.axisX + bound.dy * cut.axisY;
        if (!finiteInterval(derivative) || !(derivative.lo() > 0)) { return Reason::Ambiguous; }
        const auto proposed = LC_Interval::point(mid) - value / derivative;
        if (!finiteInterval(proposed)) { return Reason::Ambiguous; }
        const double low = std::max(root.lo(), proposed.lo()), high = std::min(root.hi(), proposed.hi());
        if (!(low <= high) || (low == root.lo() && high == root.hi())) { return Reason::Ambiguous; }
        if (!vertices(1)) { return Reason::LimitExceeded; }
        root = LC_Interval::hull(low, high); ++depth;
    }
    return Reason::None;
}

bool CacheTopologyBuilder::addCutAxis(double x, double y, const bool normalize) {
    const double length = std::hypot(x, y);
    if (!std::isfinite(length) || !(length > 0)) { return false; }
    if (normalize) { x /= length; y /= length; }
    for (const auto& axis : m_cutAxes) {
        if (!pair() || !ordering(2)) { return false; }
        if (axis.x.lo() == x && axis.y.lo() == y) { return true; }
    }
    if (!room(m_cutAxes) || !vertices(1)) { return false; }
    m_cutAxes.push_back({LC_Interval::point(x), LC_Interval::point(y)});
    return true;
}

bool CacheTopologyBuilder::addCut(const CachePathCut& cut, const std::size_t routeIndex,
                                  const std::size_t axis, std::size_t& index) {
    if (!cut.transition) {
        for (std::size_t i = 0; i < m_cuts.size(); ++i) {
            if (!pair() || !ordering(2)) { return false; }
            if (m_cutInfo[i].axis != axis || m_cuts[i].edge != cut.edge) { continue; }
            const bool contained = m_cuts[i].proofParameter.lo() <= cut.referenceParameter.lo() &&
                cut.referenceParameter.hi() <= m_cuts[i].proofParameter.hi();
            const auto domain = LC_Interval::hull(std::min(cut.proofParameter.lo(), m_cuts[i].proofParameter.lo()),
                std::max(cut.proofParameter.hi(), m_cuts[i].proofParameter.hi()));
            LC_Interval derivative;
            if (!pair() || !m_reference.events().providers().boundOwnProjectedDerivative(
                domain.lo(), domain.hi(), cut.axisX, cut.axisY, derivative)) { return false; }
            // Two IVT roots in one strictly increasing domain are the SAME root.
            // Overlap alone, a sampled coordinate or a hash is never identity.
            if (contained || (finiteInterval(derivative) && derivative.lo() > 0)) {
                if (cut.referenceParameter.hi() < m_cuts[i].referenceParameter.lo() ||
                    m_cuts[i].referenceParameter.hi() < cut.referenceParameter.lo()) {
                    m_invalidGraph = true; return false;
                }
                index = i; return true;
            }
        }
    }
    if (m_budget.remainingVertices() < 2 || !room(m_cuts) || !room(m_cutInfo)) { return limit(); }
    RS_Vector first;
    if (!cachePoint({0, 0, 0}, first)) { return false; }
    LC_CurveJet value;
    if (!pair() || !m_frame.offsetJet(middle(cut.referenceParameter), value)) { return false; }
    const double dx = value.point.x - first.x, dy = value.point.y - first.y;
    const double score = dx * dx + dy * dy;
    if (!std::isfinite(score) || !ordering()) { return false; }
    if (!vertices(2)) { return false; }
    index = m_cuts.size();
    m_cuts.push_back(cut); m_cutInfo.push_back({routeIndex, axis, false, score, std::size_t(-1), {}, {}});
    if (m_nearestCut == none || score < m_cutInfo[m_nearestCut].score) { m_nearestCut = index; }
    return true;
}

CacheTopologyBuilder::Reason CacheTopologyBuilder::inventoryCuts(const std::size_t routeIndex,
                                                               const std::size_t axisIndex) {
    const auto edge = m_route[routeIndex];
    const auto& span = m_reference.spans()[m_reference.edges()[edge].span];
    const auto axis = m_cutAxes[axisIndex];
    CurveChordBounds candidate;
    if (!pair() || !boundCacheChord(orientedSpan(0), m_frame, 0, 0, candidate)) { return Reason::Ambiguous; }
    const auto zero = [](const LC_Interval& value) { return value.lo() > 0 || value.hi() < 0; };
    const auto makeCut = [&]() {
        CachePathCut cut; cut.edge = edge; cut.span = rawSpan(0);
        cut.candidateParameter = LC_Interval::point(0);
        cut.closingSpan = rawSpan(m_data->layout.spanCount() - 1);
        cut.closingCandidateParameter = LC_Interval::point(1);
        return cut;
    };
    struct Attempt { Reason reason; bool issued = false, generated = false; };
    const auto issue = [&](const double seed, const unsigned depth) -> Attempt {
        auto cut = makeCut();
        auto reason = certifyPhaseCut(cut, seed, axis, depth);
        if (reason != Reason::None) { return {reason}; }
        const auto before = m_cuts.size();
        std::size_t index;
        if (!addCut(cut, routeIndex, axisIndex, index)) {
            return {m_budget.status() == BudgetStatus::Ok ? Reason::ReferenceUnresolved : Reason::LimitExceeded};
        }
        const bool generated = m_cuts.size() != before;
        if (generated) {
            reason = proveStartCut(index);
            if (m_budget.status() != BudgetStatus::Ok) { return {Reason::LimitExceeded, true, generated}; }
            if (reason == Reason::ReferenceUnresolved || reason == Reason::LimitExceeded) { return {reason, true, generated}; }
        }
        // A certified root without its OWN lap is not resolved by another node
        // or another cut's cyclic signature. Only explicit negative evidence can
        // dispose of it; otherwise the entire route remains unresolved.
        const bool resolved = m_cutInfo[index].proved ||
            m_cutInfo[index].exclusion.kind != CacheStartCutExclusionKind::None;
        return {resolved ? Reason::None : Reason::Ambiguous, true, generated};
    };
    // Nearest points affect scheduling only: every remaining interval is covered
    // by the exhaustive outward ledger below, including non-nearest roots.
    RS_Vector first;
    if (!cachePoint({0, 0, 0}, first)) { return Reason::Ambiguous; }
    double seed = middle(span.interior);
    if (!nearestReference(first, {edge, span.interior}, seed)) { return Reason::Ambiguous; }
    auto attempt = issue(seed, 0);
    if (attempt.reason == Reason::LimitExceeded || attempt.reason == Reason::ReferenceUnresolved ||
        (attempt.issued && attempt.reason != Reason::None)) { return attempt.reason; }

    struct Box { LC_Interval parameter; unsigned depth; };
    std::vector<Box> pending;
    if (!reserveProofQueue(pending, 0, 0, m_budget) || !vertices(1)) { return Reason::LimitExceeded; }
    pending.push_back({span.interior, 0});
    while (!pending.empty()) {
        if (!pair()) { return Reason::LimitExceeded; }
        const auto box = pending.back(); pending.pop_back();
        if (!m_budget.checkDepth(0, box.depth)) { return Reason::LimitExceeded; }
        CacheStartCutRegion region; region.edge = edge; region.axis = axisIndex;
        region.parameter = box.parameter; region.depth = box.depth;
        LC_CurveJetBounds bound;
        if (!pair() || !m_frame.boundOffsetJet(box.parameter.lo(), box.parameter.hi(), bound)) { return Reason::Ambiguous; }
        region.value = (bound.x - candidate.startX) * axis.x + (bound.y - candidate.startY) * axis.y;
        region.distance = sqrt(sqr(bound.x - candidate.startX) + sqr(bound.y - candidate.startY));
        if (!pair() || !m_reference.events().providers().boundOwnProjectedDerivative(
            box.parameter.lo(), box.parameter.hi(), axis.x, axis.y, region.derivative) ||
            !finiteInterval(region.value) || !finiteInterval(region.derivative) || !finiteInterval(region.distance)) {
            return Reason::Ambiguous;
        }
        bool classified = true;
        double split = middle(box.parameter);
        if (zero(region.value)) { region.kind = CacheStartCutRegionKind::Separated; }
        else if (region.distance.lo() > m_threshold.hi()) { region.kind = CacheStartCutRegionKind::Far; }
        else if (region.derivative.hi() < 0) { region.kind = CacheStartCutRegionKind::Reverse; }
        else {
            classified = false;
            for (std::size_t i = 0; i < m_cuts.size(); ++i) {
                if (!pair() || !ordering(8)) { return Reason::LimitExceeded; }
                const auto& cut = m_cuts[i];
                if (!cut.transition && cut.edge == edge && m_cutInfo[i].axis == axisIndex) {
                    if (cut.proofParameter.lo() <= box.parameter.lo() && box.parameter.hi() <= cut.proofParameter.hi()) {
                        if (m_cutInfo[i].proved) { region.kind = CacheStartCutRegionKind::UniqueRoot; }
                        else if (m_cutInfo[i].exclusion.kind != CacheStartCutExclusionKind::None) {
                            region.kind = CacheStartCutRegionKind::ExcludedRoot;
                        } else { return Reason::Ambiguous; }
                        region.cut = i;
                        region.derivative = cut.derivativeProjection; classified = true; break;
                    }
                    if (box.parameter.lo() < cut.proofParameter.lo() && cut.proofParameter.lo() < box.parameter.hi()) {
                        split = cut.proofParameter.lo();
                    } else if (box.parameter.lo() < cut.proofParameter.hi() && cut.proofParameter.hi() < box.parameter.hi()) {
                        split = cut.proofParameter.hi();
                    }
                }
            }
        }
        if (classified) {
            if (!room(m_cutRegions) || !vertices(1)) { return Reason::LimitExceeded; }
            m_cutRegions.push_back(region); continue;
        }
        attempt = issue(middle(box.parameter), box.depth);
        if (attempt.reason == Reason::LimitExceeded || attempt.reason == Reason::ReferenceUnresolved ||
            (attempt.issued && attempt.reason != Reason::None)) { return attempt.reason; }
        if (attempt.reason == Reason::None && attempt.generated) {
            // Reuse the popped token: the newly issued uniqueness domain now
            // classifies it, or supplies exact split boundaries on the next visit.
            pending.push_back(box); continue;
        }
        if (box.depth >= m_budget.depthLimit()) { limit(); return Reason::LimitExceeded; }
        if (!(box.parameter.lo() < split && split < box.parameter.hi())) { return Reason::Ambiguous; }
        if (std::size_t{2} > pending.max_size() - pending.size() || pending.size() + 2 > pending.capacity() ||
            !m_budget.admitSubdivision(SubdivisionKind::Proof)) { limit(); return Reason::LimitExceeded; }
        pending.push_back({LC_Interval::hull(split, box.parameter.hi()), box.depth + 1});
        pending.push_back({LC_Interval::hull(box.parameter.lo(), split), box.depth + 1});
    }
    return Reason::None;
}

CacheTopologyBuilder::Reason CacheTopologyBuilder::proveAllCuts(Packet& packet) {
    CurveChordBounds candidate;
    if (!pair() || !boundCacheChord(orientedSpan(0), m_frame, 0, 0, candidate)) { return Reason::Ambiguous; }
    if (!ordering(4)) { return Reason::LimitExceeded; }
    if (m_circle && candidate.startX.lo() <= 0 && candidate.startX.hi() >= 0 &&
        candidate.startY.lo() <= 0 && candidate.startY.hi() >= 0) {
        // At the circle centre the radial phase is a continuum, not a unique
        // correspondence. A chosen auxiliary axis must not fabricate one (C28).
        return Reason::Ambiguous;
    }
    // Every exact directed join is a distinct node proposal, even at equal world
    // coordinates. Failed nearest proposals do not select or suppress a route.
    for (std::size_t i = 0; i < m_route.size(); ++i) {
        if (!pair()) { return Reason::LimitExceeded; }
        const auto edge = m_route[i], previous = i == 0 ? m_route.size() - 1 : i - 1;
        const auto& span = m_reference.spans()[m_reference.edges()[edge].span];
        const auto& before = m_reference.spans()[m_reference.edges()[m_route[previous]].span];
        const auto& node = m_reference.events().nodes()[m_reference.edges()[edge].start.value];
        const auto error = sqrt(sqr(node.localX - candidate.startX) + sqr(node.localY - candidate.startY));
        const auto clearance = m_distance - error;
        if (!finiteInterval(error) || !finiteInterval(clearance)) { return Reason::Ambiguous; }
        if (error.hi() > m_threshold.lo() || clearance.lo() < m_floor.hi()) { continue; }
        CachePathCut cut; cut.edge = edge; cut.span = rawSpan(0); cut.candidateParameter = LC_Interval::point(0);
        cut.closingSpan = rawSpan(m_data->layout.spanCount() - 1); cut.closingCandidateParameter = LC_Interval::point(1);
        cut.referenceParameter = m_reference.events().occurrences()[span.start.value].parameter;
        cut.closingReferenceParameter = m_reference.events().occurrences()[before.end.value].parameter;
        cut.transition = m_routeJoins[previous]; cut.geometryError = error; cut.clearanceLowerBound = clearance;
        std::size_t index;
        if (!addCut(cut, i, none, index)) {
            return m_budget.status() == BudgetStatus::Ok ? Reason::ReferenceUnresolved : Reason::LimitExceeded;
        }
        const auto reason = proveStartCut(index);
        if (m_budget.status() != BudgetStatus::Ok) { return Reason::LimitExceeded; }
        if (reason == Reason::ReferenceUnresolved) { return reason; }
    }
    if (m_circle) {
        const double direction = m_frame.sourceSweep().signedSweep < 0 ? -1 : 1;
        // Preserve the exact radial plane. Separate rounded divisions by the
        // norm OR midpoints of outward boxes need not preserve orthogonality.
        // The support exclusion below still verifies exact world differences.
        const auto point = orientedSpan(0).controls[0];
        const double x = (point.x-m_sourceCentre.x)/m_frame.scale();
        const double y = (point.y-m_sourceCentre.y)/m_frame.scale();
        if (!addCutAxis(-direction*y, direction*x, false) &&
            m_budget.status() != BudgetStatus::Ok) { return Reason::LimitExceeded; }
    } else {
        RS_Vector first;
        if (!cachePoint({0, 0, 0}, first)) { return Reason::Ambiguous; }
        for (const auto edge : m_route) {
            if (!pair()) { return Reason::LimitExceeded; }
            const auto& span = m_reference.spans()[m_reference.edges()[edge].span];
            double seed = middle(span.interior);
            if (!nearestReference(first, {edge, span.interior}, seed)) { return Reason::Ambiguous; }
            LC_CurveJet jet;
            if (!pair() || !m_frame.offsetJet(seed, jet)) { return Reason::Ambiguous; }
            if (!addCutAxis(jet.first.x, jet.first.y) && m_budget.status() != BudgetStatus::Ok) { return Reason::LimitExceeded; }
        }
    }
    // Fixed seam-direction family. A unit bisector has positive projection on
    // both first nonzero one-sided endpoint derivatives unless they oppose.
    RS_Vector directions[2];
    for (unsigned end = 0; end < 2; ++end) {
        if (!pair()) { return Reason::LimitExceeded; }
        std::array<CacheBezierPoint, 4> net; std::size_t degree = 0;
        if (!boundCacheDerivativeControls(orientedSpan(end == 0 ? 0 : m_data->layout.spanCount() - 1),
            m_frame, 0, 1, net, degree)) { return Reason::Ambiguous; }
        for (std::size_t j = 0; j <= degree; ++j) {
            if (!pair()) { return Reason::LimitExceeded; }
            const auto k = end == 0 ? j : degree - j;
            const double x = middle(net[k].x), y = middle(net[k].y), length = std::hypot(x, y);
            if (std::isfinite(length) && length > 0) { directions[end] = {x / length, y / length}; break; }
        }
    }
    if (!addCutAxis(directions[0].x + directions[1].x, directions[0].y + directions[1].y) &&
        m_budget.status() != BudgetStatus::Ok) { return Reason::LimitExceeded; }
    if (m_cutAxes.empty()) { return Reason::Ambiguous; }
    for (std::size_t axis = 0; axis < m_cutAxes.size(); ++axis) {
        for (std::size_t i = 0; i < m_route.size(); ++i) {
            if (!pair()) { return Reason::LimitExceeded; }
            const auto reason = inventoryCuts(i, axis);
            if (reason != Reason::None) { return reason; }
        }
    }
    if (m_cutAlternatives.empty()) { return Reason::Ambiguous; }
    for (const auto& info : m_cutInfo) {
        if (!pair()) { return Reason::LimitExceeded; }
        if (!info.proved && info.exclusion.kind == CacheStartCutExclusionKind::None) { return Reason::Ambiguous; }
    }
    // Every accepted packet was proved independently; all use the same immutable
    // least-edge directed route and exact join keys. Only rotation changed.
    packet = std::move(m_cutAlternatives.front());
    return Reason::None;
}

bool CacheTopologyBuilder::endpointChordsParallel(const bool start, const std::size_t coefficient) {
    const auto span = orientedSpan(start ? 0 : m_data->layout.spanCount() - 1);
    if (coefficient >= span.degree || !pair() || !ordering()) { return false; }
    const Rational vx = exactDouble(span.controls[coefficient + 1].x) - exactDouble(span.controls[coefficient].x);
    const Rational vy = exactDouble(span.controls[coefficient + 1].y) - exactDouble(span.controls[coefficient].y);
    if (vx == 0 && vy == 0) { return false; }
    const auto& endpoint = span.controls[start ? 0 : span.degree];
    for (std::size_t k = 0; k <= span.degree; ++k) {
        if (!pair() || !ordering()) { return false; }
        const Rational x = exactDouble(span.controls[k].x) - exactDouble(endpoint.x);
        const Rational y = exactDouble(span.controls[k].y) - exactDouble(endpoint.y);
        if (x * vy - y * vx != 0) { return false; }
    }
    return true;
}

bool CacheTopologyBuilder::excludeCircleSupport(const std::size_t index, const bool start,
                                               const std::size_t coefficient) {
    const auto& cut = m_cuts[index];
    if (!m_circle || cut.transition) { return false; }
    if (cut.axisX.lo() != cut.axisX.hi() || cut.axisY.lo() != cut.axisY.hi()) { return false; }
    const auto span = orientedSpan(start ? 0 : m_data->layout.spanCount() - 1);
    const auto point = orientedSpan(0).controls[0];
    if (coefficient >= span.degree || !pair() || !ordering(3)) { return false; }
    // Exact binary64 rational predicates, at most four controls. The phase plane
    // must pass through the circle centre EXACTLY; an interval containing zero
    // or a near-radial direction cannot confer this support certificate.
    // pointToFrame translates and scales by a positive power of two, WITHOUT
    // rotation. World differences and local axes therefore have the same exact
    // orthogonality, including when the ellipse's major vector is rotated.
    const Rational px = exactDouble(point.x) - exactDouble(m_sourceCentre.x);
    const Rational py = exactDouble(point.y) - exactDouble(m_sourceCentre.y);
    if ((px == 0 && py == 0) ||
        px * exactDouble(cut.axisX.lo()) + py * exactDouble(cut.axisY.lo()) != 0) { return false; }
    const auto& endpoint = span.controls[start ? 0 : span.degree];
    for (std::size_t k = 0; k <= span.degree; ++k) {
        if (!pair() || !ordering()) { return false; }
        const Rational x = exactDouble(span.controls[k].x) - exactDouble(endpoint.x);
        const Rational y = exactDouble(span.controls[k].y) - exactDouble(endpoint.y);
        if (x * py - y * px != 0) { return false; }
    }
    if (!pair() || !ordering()) { return false; }
    const Rational vx = exactDouble(span.controls[coefficient + 1].x) - exactDouble(span.controls[coefficient].x);
    const Rational vy = exactDouble(span.controls[coefficient + 1].y) - exactDouble(span.controls[coefficient].y);
    const Rational direction = vx * px + vy * py;
    if (!(start ? direction > 0 : direction < 0)) { return false; }
    LC_Interval x, y;
    LC_CurveJetBounds root;
    if (!pair() || !m_frame.pointToFrame(point, x, y) || !pair() ||
        !m_frame.boundOffsetJet(cut.referenceParameter.lo(), cut.referenceParameter.hi(), root)) { return false; }
    const auto branch = root.x * x + root.y * y;
    if (!finiteInterval(branch) || !(branch.lo() > 0)) { return false; }
    // The root is the UNIQUE positive radial support point of this circle.
    // All candidate chords here are radial. At an outward first chord, or an
    // inward last chord, reference progress toward/from that maximum is strictly
    // backwards on the candidate chord axis. No positive-length endpoint cell
    // can satisfy the required projected order. This is an exclusion of THIS
    // root, not a borrowed node lap or mere failure of an orientation test.
    auto& evidence = m_cutInfo[index].exclusion;
    evidence.bound = branch; evidence.start = start; evidence.coefficient = coefficient;
    evidence.centre = m_sourceCentre; evidence.point = point;
    evidence.kind = CacheStartCutExclusionKind::CircleSupport;
    return true;
}

CacheTopologyBuilder::Reason CacheTopologyBuilder::proveStartCut(const std::size_t index) {
    const auto& cut = m_cuts[index];
    if (cut.geometryError.lo() > m_threshold.hi()) {
        auto& evidence = m_cutInfo[index].exclusion;
        evidence.bound = cut.geometryError; evidence.kind = CacheStartCutExclusionKind::Distance;
        return Reason::Topology; // cut-specific negative evidence, NOT public path multiplicity
    }
    if (cut.geometryError.hi() > m_threshold.lo() || cut.clearanceLowerBound.lo() < m_floor.hi()) {
        return Reason::Ambiguous;
    }
    // Each one-sided cache direction must agree with THIS issued interior cut.
    if (!cut.transition) {
        LC_CurveJetBounds root;
        if (!pair() || !m_frame.boundOffsetJet(cut.referenceParameter.lo(), cut.referenceParameter.hi(), root)) {
            return Reason::Ambiguous;
        }
        for (const bool start : {true, false}) {
            if (!pair()) { return Reason::LimitExceeded; }
            std::array<CacheBezierPoint, 4> net;
            std::size_t degree = 0;
            if (!boundCacheDerivativeControls(orientedSpan(start ? 0 : m_data->layout.spanCount() - 1),
                m_frame, 0, 1, net, degree)) { return Reason::Ambiguous; }
            bool proved = false;
            for (std::size_t offset = 0; offset <= degree; ++offset) {
                if (!pair()) { return Reason::LimitExceeded; }
                const auto i = start ? offset : degree - offset;
                const bool zero = net[i].x.lo() == 0 && net[i].x.hi() == 0 && net[i].y.lo() == 0 && net[i].y.hi() == 0;
                if (zero) { continue; }
                const auto actualDirection = root.dx * net[i].x + root.dy * net[i].y;
                if (!finiteInterval(actualDirection)) { return Reason::Ambiguous; }
                // matchCell uses its FINITE candidate chord, not this leading
                // derivative, as projection axis. A bending cubic can have a
                // negative endpoint dot while both curves progress on that chord.
                // Only a wholly collinear endpoint span forces every nonzero
                // endpoint chord to the leading derivative's axis.
                if (actualDirection.hi() < 0 && endpointChordsParallel(start, i)) {
                    auto& evidence = m_cutInfo[index].exclusion;
                    evidence.bound = actualDirection; evidence.start = start; evidence.coefficient = i;
                    evidence.kind = CacheStartCutExclusionKind::BackwardEndpoint;
                    return Reason::Topology;
                }
                if (excludeCircleSupport(index, start, i)) { return Reason::Topology; }
                if (m_budget.status() != BudgetStatus::Ok) { return Reason::LimitExceeded; }
                proved = true; break;
            }
            if (!proved) { return Reason::Ambiguous; }
        }
        // The phase axis proves only the root. It need not be a projection axis
        // for the endpoint cache cell: the real finite-chord proof below decides
        // that. Failed leading-tangent alignment cannot suppress an own lap.
    }
    m_cutInfo[index].beforeLap = m_budget.consumed();
    Packet packet; packet.cutIndex = index;
    auto reason = proveRoute(packet, &cut);
    if (reason == Reason::None && m_data->contacts && m_data->contacts->contactCount() != 0) {
        reason = qualifyContacts(&packet);
    }
    if (reason != Reason::None) { return reason; }
    if (!room(m_cutAlternatives) || !vertices(1)) { return Reason::LimitExceeded; }
    m_cutInfo[index].packet = m_cutAlternatives.size();
    m_cutAlternatives.push_back(std::move(packet));
    m_cutInfo[index].proved = true;
    ++m_data->searchStats.cutsProved;
    return Reason::None;
}

CacheTopologyBuilder::Reason CacheTopologyBuilder::qualifyContacts(Packet* packet) {
    if (!m_contactStatus) {
        auto contacts = analyseCacheContacts(m_data->layout, m_frame, m_reversed, m_data->closed, m_budget);
        m_contactStatus = contacts.status;
        if (contacts.status == LC_IntersectionStatus::Ok && contacts.analysis) { m_data->contacts = std::move(contacts.analysis); }
    }
    if (*m_contactStatus == LC_IntersectionStatus::LimitExceeded) { return Reason::LimitExceeded; }
    if (*m_contactStatus != LC_IntersectionStatus::Ok || !m_data->contacts) { return Reason::Ambiguous; }
    std::vector<ReferenceNodeId> frontiers;
    if (m_routeJoins.size() > frontiers.max_size() - 2 || !room(frontiers, m_routeJoins.size() + 2)) {
        return Reason::LimitExceeded;
    }
    const auto append = [&](const ReferenceNodeId node) {
        if (!vertices(1)) { return false; }
        frontiers.push_back(node); return true;
    };
    if (!m_data->closed && !append(m_reference.edges()[m_route.front()].start)) { return Reason::LimitExceeded; }
    for (const auto& join : m_routeJoins) {
        if (!pair() || !append(m_reference.edges()[join.incoming].end)) { return Reason::LimitExceeded; }
    }
    if (!m_data->closed && !append(m_reference.edges()[m_route.back()].end)) { return Reason::LimitExceeded; }
    bool required = false;
    for (std::size_t i = 0; i < frontiers.size() && !required; ++i) {
        if (!pair()) { return Reason::LimitExceeded; }
        for (std::size_t j = 0; j < i; ++j) {
            if (!pair()) { return Reason::LimitExceeded; }
            if (frontiers[i].value == frontiers[j].value) { required = true; break; }
        }
    }
    const bool present = m_data->contacts->contactCount() != 0;
    if (required != present) { return Reason::Topology; }
    if (!required || !packet) { return Reason::None; }
    if (!room(packet->contactPorts, frontiers.size())) { return Reason::LimitExceeded; }
    const auto locate = [&](const std::size_t edge, const ReferenceEdgeSide side,
                            const ReferenceOccurrenceId occurrence, const CachePathEndpoint*& found) {
        found = nullptr;
        for (const auto& endpoint : packet->endpoints) {
            if (!pair()) { return false; }
            if (endpoint.edge != edge || endpoint.side != side || endpoint.occurrence.value != occurrence.value) { continue; }
            if (found) { return false; }
            found = &endpoint;
        }
        return found != nullptr;
    };
    const auto position = [&](const CachePathEndpoint& endpoint, CacheContactPosition& output) {
        if (!pair() || endpoint.span >= m_data->layout.spanCount()) { return false; }
        output = {m_reversed ? m_data->layout.spanCount()-1-endpoint.span : endpoint.span, endpoint.candidateParameter};
        return true;
    };
    const auto addPort = [&](const ReferenceNodeId node, const CachePathEndpoint& first,
                             const CachePathEndpoint* second) {
        CacheContactPort port; port.referenceNode = node.value;
        port.positionCount = second ? 2 : 1;
        if (!position(first, port.positions[0]) || (second && !position(*second, port.positions[1])) || !vertices(1)) {
            return false;
        }
        packet->contactPorts.push_back(port); return true;
    };
    const CachePathEndpoint *first = nullptr, *second = nullptr;
    if (!m_data->closed) {
        const auto edge = m_route.front();
        const auto& span = m_reference.spans()[m_reference.edges()[edge].span];
        if (!locate(edge, ReferenceEdgeSide::Start, span.start, first) || !addPort(frontiers.front(), *first, nullptr)) {
            return m_budget.status() == BudgetStatus::Ok ? Reason::ReferenceUnresolved : Reason::LimitExceeded;
        }
    }
    for (std::size_t i = 0; i < m_routeJoins.size(); ++i) {
        if (!pair()) { return Reason::LimitExceeded; }
        const auto& join = m_routeJoins[i];
        if (!locate(join.incoming, ReferenceEdgeSide::End, join.from, first) ||
            !locate(join.outgoing, ReferenceEdgeSide::Start, join.to, second) ||
            !addPort(frontiers[i + (m_data->closed ? 0 : 1)], *first, second)) {
            return m_budget.status() == BudgetStatus::Ok ? Reason::ReferenceUnresolved : Reason::LimitExceeded;
        }
    }
    if (!m_data->closed) {
        const auto edge = m_route.back();
        const auto& span = m_reference.spans()[m_reference.edges()[edge].span];
        if (!locate(edge, ReferenceEdgeSide::End, span.end, first) || !addPort(frontiers.back(), *first, nullptr)) {
            return m_budget.status() == BudgetStatus::Ok ? Reason::ReferenceUnresolved : Reason::LimitExceeded;
        }
    }
    auto matched = matchCacheContacts(*m_data->contacts, packet->contactPorts, m_budget);
    switch (matched.status) {
    case CacheContactMatchStatus::Matched: packet->contactMatches = std::move(matched.matches); return Reason::None;
    case CacheContactMatchStatus::Topology: return Reason::Topology;
    case CacheContactMatchStatus::LimitExceeded: return Reason::LimitExceeded;
    case CacheContactMatchStatus::InvalidInput: return Reason::ReferenceUnresolved;
    case CacheContactMatchStatus::Ambiguous: return Reason::Ambiguous;
    }
    return Reason::Ambiguous;
}

LC_OffsetCheckResult CacheTopologyBuilder::run(const RS_SplineData& cache,
                                             const LC_EllipseOffsetDefinition& definition,
                                             const double tolerance, WorkBudget& budget) {
    LC_OffsetCheckResult out;
    const auto finish = [&]() {
        if (budget.status() == BudgetStatus::LimitExceeded) { out.reason = Reason::LimitExceeded; out.analysis.reset(); }
        else if (budget.status() == BudgetStatus::InvalidInput) { out.reason = Reason::InvalidInput; out.analysis.reset(); }
        out.work = budget.consumed(); return std::move(out);
    };
    if (budget.status() != BudgetStatus::Ok || !std::isfinite(tolerance) || !(tolerance > 0) ||
        !std::isfinite(definition.distance) || !(definition.distance > 0) ||
        !std::isfinite(definition.relTolerance) || !(definition.relTolerance > 0)) { return finish(); }
    const double distance = definition.towardCentre ? -definition.distance : definition.distance;
    if (!ReferenceFrame::create(definition.basis, distance)) { return finish(); }
    auto layout = inspectCacheLayout(cache, budget);
    if (layout.status != CacheLayoutStatus::Ok) {
        out.reason = layout.status == CacheLayoutStatus::LimitExceeded ? Reason::LimitExceeded : Reason::Layout;
        return finish();
    }
    if (definition.distance <= tolerance) { out.reason = Reason::TooSmall; return finish(); }
    // Exact constant/repeated/retraced Bernstein pieces cannot belong to an exact-once path.
    for (std::size_t i = 0; i < layout.spanCount(); ++i) {
        if (!budget.consumePairs(1)) { return finish(); }
        const auto& a = layout.spans[i];
        bool constant = true;
        for (std::size_t k = 1; k <= a.degree; ++k) {
            constant = constant && a.controls[k].x == a.controls[0].x && a.controls[k].y == a.controls[0].y;
        }
        if (constant) { out.reason = Reason::Topology; out.span = i; return finish(); }
        for (std::size_t j = 0; j < i; ++j) {
            if (!budget.consumePairs(1)) { return finish(); }
            const auto& b = layout.spans[j];
            bool same = true, reverse = true;
            for (std::size_t k = 0; k <= a.degree; ++k) {
                same = same && a.controls[k].x == b.controls[k].x && a.controls[k].y == b.controls[k].y;
                reverse = reverse && a.controls[k].x == b.controls[a.degree - k].x &&
                    a.controls[k].y == b.controls[a.degree - k].y;
            }
            if (same || reverse) { out.reason = Reason::Topology; out.span = i; return finish(); }
        }
    }
    const auto& first = cache.controlPoints.front(); const auto& last = cache.controlPoints.back();
    const bool closed = first.x == last.x && first.y == last.y;
    if ((cache.m_periodicFlag && !cache.m_closedFlag) || ((cache.m_closedFlag || cache.m_periodicFlag) && !closed)) {
        out.reason = Reason::Topology; return finish();
    }
    auto reference = analyseReferenceComponents(definition.basis, distance, tolerance, budget);
    if (reference.status != LC_IntersectionStatus::Ok || !reference.analysis) {
        out.reason = reference.status == LC_IntersectionStatus::LimitExceeded ? Reason::LimitExceeded : Reason::ReferenceUnresolved;
        return finish();
    }
    if (reference.analysis->edges().empty()) { out.reason = Reason::OffCurve; return finish(); }
    if (budget.remainingVertices() == 0) { budget.latchLimitExceeded(); return finish(); }
    auto data = std::make_unique<CacheTopologyAnalysis::Impl>();
    if (!budget.consumeVertices(1)) { return finish(); }
    data->layout = std::move(layout); data->reference = std::move(reference.analysis); data->closed = closed;
    CacheTopologyBuilder builder{budget, definition, tolerance, std::move(data)};
    if (!finiteInterval(builder.m_threshold) || !(builder.m_threshold.lo() > 0) ||
        !finiteInterval(builder.m_distance) || !finiteInterval(builder.m_floor)) { out.reason = Reason::Ambiguous; return finish(); }
    for (const auto position : {Position{0, 0, 0}, Position{builder.m_data->layout.spanCount() - 1, 1, 0}}) {
        const auto separated = builder.separatedPoint(position);
        if (separated == Reason::OffCurve || separated == Reason::LimitExceeded) {
            out.reason = separated; out.span = builder.m_failureSpan; return finish();
        }
    }
    const bool complete = builder.search();
    out.span = builder.m_failureSpan;
    if (builder.m_successes >= 2) { out.reason = Reason::Topology; }
    else if (!complete || builder.m_invalidGraph) { out.reason = Reason::Ambiguous; }
    else if (builder.m_unresolved) { out.reason = Reason::Ambiguous; }
    else if (builder.m_successes != 1) { out.reason = Reason::Topology; }
    else {
        if (!budget.consumeVertices(1)) { return finish(); }
        std::unique_ptr<const CacheTopologyAnalysis> owner{new CacheTopologyAnalysis{std::move(builder.m_data)}};
        out.analysis = std::move(owner);
        out.reason = Reason::None; out.span = none;
    }
    return finish();
}

LC_OffsetCheckResult checkCache(const RS_SplineData& cache, const LC_EllipseOffsetDefinition& definition,
                                const double tolerance, WorkBudget& budget) {
    return CacheTopologyBuilder::run(cache, definition, tolerance, budget);
}
LC_OffsetCheckResult checkCache(const RS_SplineData& cache, const LC_EllipseOffsetDefinition& definition,
                                const double tolerance, const LC_OffsetCheckLimits& limits) {
    WorkBudget budget{limits};
    return checkCache(cache, definition, tolerance, budget);
}

CacheTopologyAnalysis::CacheTopologyAnalysis(std::unique_ptr<Impl> impl) : m_impl{std::move(impl)} {}
CacheTopologyAnalysis::~CacheTopologyAnalysis() = default;
const CacheLayoutResult& CacheTopologyAnalysis::layout() const noexcept { return m_impl->layout; }
const ReferenceComponentAnalysis& CacheTopologyAnalysis::reference() const noexcept { return *m_impl->reference; }
const std::vector<std::size_t>& CacheTopologyAnalysis::edges() const noexcept { return m_impl->edges; }
const std::vector<CachePathJoin>& CacheTopologyAnalysis::joins() const noexcept { return m_impl->joins; }
const std::vector<CachePathPiece>& CacheTopologyAnalysis::pieces() const noexcept { return m_impl->pieces; }
const std::vector<CachePathEndpoint>& CacheTopologyAnalysis::endpoints() const noexcept { return m_impl->endpoints; }
bool CacheTopologyAnalysis::closed() const noexcept { return m_impl->closed; }
const std::optional<CachePathCut>& CacheTopologyAnalysis::cut() const noexcept { return m_impl->cut; }
const std::optional<ReferenceTerminal>& CacheTopologyAnalysis::startTerminal() const noexcept { return m_impl->startTerminal; }
const std::optional<ReferenceTerminal>& CacheTopologyAnalysis::endTerminal() const noexcept { return m_impl->endTerminal; }
const std::vector<CacheStartCutAxis>& CacheTopologyAnalysis::startCutAxes() const noexcept { return m_impl->startCutAxes; }
const std::vector<CachePathCut>& CacheTopologyAnalysis::startCuts() const noexcept { return m_impl->startCuts; }
const std::vector<CacheStartCutRegion>& CacheTopologyAnalysis::startCutRegions() const noexcept { return m_impl->startCutRegions; }
const std::vector<CachePathPiece>& CacheTopologyAnalysis::startCutPieces(const std::size_t cut) const noexcept {
    static const std::vector<CachePathPiece> empty;
    if (cut >= m_impl->startCutInfo.size() || !m_impl->startCutInfo[cut].proved) { return empty; }
    if (cut == m_impl->searchStats.selectedCut) { return m_impl->pieces; }
    const auto packet = m_impl->startCutInfo[cut].packet;
    return packet < m_impl->cutAlternatives.size() ? m_impl->cutAlternatives[packet].pieces : empty;
}
CacheStartCutExclusion CacheTopologyAnalysis::startCutExclusion(const std::size_t cut) const noexcept {
    return cut < m_impl->startCutInfo.size() ? m_impl->startCutInfo[cut].exclusion : CacheStartCutExclusion{};
}
std::optional<CheckWork> CacheTopologyAnalysis::startCutLapAdmission(const std::size_t cut) const noexcept {
    return cut < m_impl->startCutInfo.size() ? m_impl->startCutInfo[cut].beforeLap : std::nullopt;
}
const CacheTopologySearchStats& CacheTopologyAnalysis::searchStats() const noexcept { return m_impl->searchStats; }

} // namespace LC_EllipseOffsetGeometry
