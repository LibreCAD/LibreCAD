/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Ellipse offset cache bounds and local topology witnesses.

#include "lc_ellipseoffsetgeometrydetail.h"
#include <utility>

using namespace LC_EllipseOffsetGeometry::detail;

namespace LC_EllipseOffsetGeometry {

struct CacheBoundsAnalysis::Impl {
    CacheLayoutResult layout;
    std::unique_ptr<const ReferenceComponentAnalysis> reference;
    std::vector<CacheBoundsWitness> witnesses;
    LC_Interval threshold, distance, floor;
};

namespace {
bool distanceToSegment(const LC_Interval& x, const LC_Interval& y,
                       const CurveChordBounds& segment, double& upper) {
    const auto dx = segment.endX - segment.startX, dy = segment.endY - segment.startY;
    const auto length = sqr(dx) + sqr(dy);
    LC_Interval distance;
    if (finiteInterval(length) && length.isPositive()) {
        const auto projection = ((x - segment.startX) * dx + (y - segment.startY) * dy) / length;
        if (!finiteInterval(projection)) { return false; }
        const auto clamp = [](const double t) { return std::max(0.0, std::min(1.0, t)); };
        const auto t = LC_Interval::hull(clamp(projection.lo()), clamp(projection.hi()));
        distance = sqrt(sqr(x - (segment.startX + t * dx)) + sqr(y - (segment.startY + t * dy)));
    } else {
        const auto a = sqrt(sqr(x - segment.startX) + sqr(y - segment.startY));
        const auto b = sqrt(sqr(x - segment.endX) + sqr(y - segment.endY));
        if (!finiteInterval(a) || !finiteInterval(b)) { return false; }
        distance = LC_Interval::hull(0, std::min(a.hi(), b.hi()));
    }
    if (!finiteInterval(distance)) { return false; }
    upper = distance.hi(); return true;
}

bool chordHausdorff(const CurveChordBounds& a, const CurveChordBounds& b, LC_Interval& out) {
    double aa, ab, ba, bb;
    if (!distanceToSegment(a.startX, a.startY, b, aa) || !distanceToSegment(a.endX, a.endY, b, ab) ||
        !distanceToSegment(b.startX, b.startY, a, ba) || !distanceToSegment(b.endX, b.endY, a, bb)) { return false; }
    out = LC_Interval::hull(0, std::max({aa, ab, ba, bb})); return true;
}

bool canSplit(const LC_Interval& interval) {
    const double mid = middle(interval);
    return interval.lo() < mid && mid < interval.hi();
}

bool canSplit(const CacheDyadicDomain& domain) {
    return canSplit(domain.parameter) && domain.index <= (std::numeric_limits<std::size_t>::max() - 1) / 2;
}

double subdivisionSize(const CurveChordBounds& chord) {
    const double size = std::hypot(chord.x.hi() - chord.x.lo(), chord.y.hi() - chord.y.lo());
    return std::max(size, chord.deviation.hi());
}

// Each proof checks its own depth and direction limits before charging one subdivision.
template<typename Cell>
bool queueSubdivision(const Cell& cell, const bool splitCache, std::vector<Cell>& pending, WorkBudget& budget) {
    if (std::size_t{2} > pending.max_size() - pending.size() || pending.size() + 2 > pending.capacity() ||
        !budget.admitSubdivision(splitCache ? SubdivisionKind::Candidate : SubdivisionKind::Proof)) { return false; }
    Cell left = cell, right = cell;
    if (splitCache) {
        const double mid = middle(cell.cache.parameter);
        left.cache.parameter = LC_Interval::hull(cell.cache.parameter.lo(), mid);
        right.cache.parameter = LC_Interval::hull(mid, cell.cache.parameter.hi());
        left.cache.index = 2 * cell.cache.index; right.cache.index = 2 * cell.cache.index + 1;
        ++left.cache.depth; ++right.cache.depth;
    } else {
        const double mid = middle(cell.reference);
        left.reference = LC_Interval::hull(cell.reference.lo(), mid);
        right.reference = LC_Interval::hull(mid, cell.reference.hi());
        ++left.referenceDepth; ++right.referenceDepth;
    }
    pending.push_back(std::move(right)); pending.push_back(std::move(left));
    return true;
}

template<typename Witness, typename Matches>
bool spansCovered(const std::size_t spanCount, const std::vector<Witness>& witnesses, WorkBudget& budget,
                  Matches matches) {
    for (std::size_t span = 0; span < spanCount; ++span) {
        if (!budget.consumePairs(1)) { return false; }
        double covered = 0;
        while (covered < 1) {
            if (!budget.consumePairs(1)) { return false; }
            double next = covered;
            for (const auto& witness : witnesses) {
                if (!budget.consumePairs(1)) { return false; }
                if (matches(witness, span) && witness.cache.parameter.lo() <= covered) {
                    next = std::max(next, witness.cache.parameter.hi());
                }
            }
            if (!(next > covered)) { return false; }
            covered = next;
        }
    }
    return true;
}
} // namespace

namespace detail {
bool boxDistance(const LC_Interval& ax, const LC_Interval& ay,
                 const LC_Interval& bx, const LC_Interval& by, LC_Interval& out) {
    const auto gap = [](const LC_Interval& a, const LC_Interval& b) {
        if (a.hi() < b.lo()) { return LC_Interval::point(b.lo()) - LC_Interval::point(a.hi()); }
        if (b.hi() < a.lo()) { return LC_Interval::point(a.lo()) - LC_Interval::point(b.hi()); }
        return LC_Interval::point(0);
    };
    out = sqrt(sqr(gap(ax, bx)) + sqr(gap(ay, by)));
    return finiteInterval(out);
}

CachePairCertificate proveCachePair(const CacheSpan& span, const ReferenceFrame& frame,
                                    const LC_Interval& cacheParameter, const LC_Interval& referenceParameter,
                                    const CacheWitnessKind kind, const LC_Interval& nodeX, const LC_Interval& nodeY,
                                    const LC_Interval& fringeError, const LC_Interval& threshold,
                                    const LC_Interval& distance, const LC_Interval& floor) {
    CachePairCertificate proof;
    if (!boundCacheChord(span, frame, cacheParameter.lo(), cacheParameter.hi(), proof.candidate)) { return proof; }
    LC_Interval lower, error, candidateNode;
    if (kind == CacheWitnessKind::Interior) {
        if (!boundReferenceChord(frame, referenceParameter.lo(), referenceParameter.hi(), proof.reference) ||
            !boxDistance(proof.candidate.x, proof.candidate.y, proof.reference.x, proof.reference.y, lower)) { return proof; }
        if (lower.lo() > threshold.hi()) { proof.disposition = CachePairDisposition::Separated; return proof; }
        LC_Interval chord;
        if (!chordHausdorff(proof.candidate, proof.reference, chord)) { return proof; }
        error = proof.candidate.deviation + proof.reference.deviation + chord;
    } else {
        if (!boxDistance(proof.candidate.x, proof.candidate.y, nodeX, nodeY, lower)) { return proof; }
        if ((lower - fringeError).lo() > threshold.hi()) { proof.disposition = CachePairDisposition::Separated; return proof; }
        const auto a = sqrt(sqr(proof.candidate.startX - nodeX) + sqr(proof.candidate.startY - nodeY));
        const auto b = sqrt(sqr(proof.candidate.endX - nodeX) + sqr(proof.candidate.endY - nodeY));
        if (!finiteInterval(a) || !finiteInterval(b)) { return proof; }
        candidateNode = proof.candidate.deviation + LC_Interval::hull(0, std::max(a.hi(), b.hi()));
        error = candidateNode + fringeError;
    }
    proof.clearance = distance - (kind == CacheWitnessKind::Interior ? error : candidateNode);
    if (!finiteInterval(error) || !finiteInterval(proof.clearance)) { return proof; }
    proof.geometryError = error;
    proof.candidateNodeError = candidateNode;
    proof.disposition = error.hi() <= threshold.lo() && proof.clearance.lo() >= floor.hi()
        ? CachePairDisposition::Within : CachePairDisposition::Refine;
    return proof;
}
} // namespace detail

class CacheBoundsBuilder {
public:
    static CacheBoundsResult run(const RS_SplineData& cache, const RS_EllipseData& basis,
                                const double distance, const double tolerance, WorkBudget& budget) {
        CacheBoundsResult out;
        const auto finish = [&]() { out.work = budget.consumed(); return std::move(out); };
        if (budget.status() != BudgetStatus::Ok) {
            if (budget.status() == BudgetStatus::LimitExceeded) { out.status = CacheBoundsStatus::LimitExceeded; }
            return finish();
        }
        if (!std::isfinite(distance) || distance == 0 || !std::isfinite(tolerance) || !(tolerance > 0)) {
            return finish();
        }
        auto layout = inspectCacheLayout(cache, budget);
        out.layoutStatus = layout.status; out.layoutWork = budget.consumed();
        if (layout.status != CacheLayoutStatus::Ok) {
            out.status = layout.status == CacheLayoutStatus::LimitExceeded ? CacheBoundsStatus::LimitExceeded :
                layout.status == CacheLayoutStatus::InvalidLayout ? CacheBoundsStatus::InvalidLayout : CacheBoundsStatus::InvalidInput;
            return finish();
        }
        auto reference = analyseReferenceComponents(basis, distance, tolerance, budget);
        out.referenceStatus = reference.status; out.referenceReason = reference.reason;
        out.eventReason = reference.eventReason; out.referenceWork = budget.consumed();
        if (reference.status != LC_IntersectionStatus::Ok || !reference.analysis) {
            out.status = reference.status == LC_IntersectionStatus::LimitExceeded ? CacheBoundsStatus::LimitExceeded :
                CacheBoundsStatus::ReferenceRefusal;
            return finish();
        }
        if (reference.analysis->edges().empty()) { out.status = CacheBoundsStatus::OffCurve; return finish(); }
        if (!budget.consumeVertices(1)) { out.status = CacheBoundsStatus::LimitExceeded; return finish(); }
        auto data = std::make_unique<CacheBoundsAnalysis::Impl>();
        data->layout = std::move(layout); data->reference = std::move(reference.analysis);
        const auto scale = LC_Interval::point(data->reference->events().providers().frame().scale());
        data->threshold = LC_Interval::point(2) * LC_Interval::point(tolerance) / scale;
        data->distance = LC_Interval::point(std::abs(distance)) / scale;
        data->floor = (LC_Interval::point(std::abs(distance)) - LC_Interval::point(2.5) *
                       LC_Interval::point(tolerance)) / scale;
        CacheBoundsBuilder builder{budget, std::move(data)};
        if (builder.prepare() && builder.compareAll() && builder.covered()) {
            out.analysis.reset(new CacheBoundsAnalysis{std::move(builder.m_data)});
        }
        out.status = builder.m_status;
        return finish();
    }
private:
    static constexpr std::size_t none = std::size_t(-1);
    struct Fragment {
        CacheWitnessKind kind = CacheWitnessKind::Interior;
        std::size_t edge = none;
        ReferenceOccurrenceId occurrence;
        ReferenceNodeId node;
        LC_Interval parameter, x, y, fringeError;
    };
    struct Cell {
        CacheDyadicDomain cache;
        LC_Interval reference;
        unsigned referenceDepth = 0;
    };
    CacheBoundsBuilder(WorkBudget& budget, std::unique_ptr<CacheBoundsAnalysis::Impl> data)
        : m_budget{budget}, m_data{std::move(data)} {}
    const ReferenceFrame& frame() const { return m_data->reference->events().providers().frame(); }
    bool fail(const CacheBoundsStatus status) { m_status = status; return false; }
    bool limit() { m_budget.latchLimitExceeded(); return fail(CacheBoundsStatus::LimitExceeded); }
    bool pair() { return m_budget.consumePairs(1) || limit(); }
    bool vertices(const std::size_t count) { return m_budget.consumeVertices(count) || limit(); }
    template<typename T> bool room(std::vector<T>& values) {
        return (m_budget.remainingVertices() != 0 && reserveAdditional(values, 1, m_budget)) || limit();
    }
    bool prepare() {
        if (!finiteInterval(m_data->threshold) || !(m_data->threshold.lo() > 0) ||
            !finiteInterval(m_data->distance) || !finiteInterval(m_data->floor)) { return fail(CacheBoundsStatus::Ambiguous); }
        const auto& reference = *m_data->reference;
        const auto& events = reference.events();
        std::vector<std::size_t> fringeIndex;
        if (events.occurrences().size() > m_budget.remainingVertices() ||
            !reserveAdditional(fringeIndex, events.occurrences().size(), m_budget) ||
            !vertices(events.occurrences().size())) { return limit(); }
        fringeIndex.assign(events.occurrences().size(), none);
        for (std::size_t i = 0; i < reference.fringes().size(); ++i) {
            if (!pair()) { return false; }
            const auto id = reference.fringes()[i].occurrence.value;
            if (id >= fringeIndex.size() || fringeIndex[id] != none) { return fail(CacheBoundsStatus::InvalidInput); }
            fringeIndex[id] = i;
        }
        for (std::size_t e = 0; e < reference.edges().size(); ++e) {
            if (!pair()) { return false; }
            const auto& edge = reference.edges()[e];
            if (edge.span >= reference.spans().size()) { return fail(CacheBoundsStatus::InvalidInput); }
            const auto& span = reference.spans()[edge.span];
            if (span.visibility != ReferenceVisibility::Visible) { return fail(CacheBoundsStatus::InvalidInput); }
            if (!room(m_fragments) || !vertices(1)) { return false; }
            Fragment interior; interior.edge = e; interior.parameter = span.interior;
            m_fragments.push_back(interior);
            for (const bool start : {true, false}) {
                if (!pair()) { return false; }
                const auto id = start ? span.start : span.end;
                const auto node = start ? edge.start : edge.end;
                if (id.value >= fringeIndex.size() || fringeIndex[id.value] == none || node.value >= events.nodes().size() ||
                    events.occurrences()[id.value].role != ReferenceRole::Own ||
                    events.occurrences()[id.value].node.value != node.value) { return fail(CacheBoundsStatus::InvalidInput); }
                const auto& fringe = reference.fringes()[fringeIndex[id.value]];
                const auto& point = events.nodes()[node.value];
                const auto error = sqrt(sqr(fringe.localX - point.localX) + sqr(fringe.localY - point.localY));
                if (!finiteInterval(error)) { return fail(CacheBoundsStatus::Ambiguous); }
                if (!room(m_fragments) || !vertices(1)) { return false; }
                Fragment fragment;
                fragment.kind = start ? CacheWitnessKind::StartFringe : CacheWitnessKind::EndFringe;
                fragment.edge = e; fragment.occurrence = id; fragment.node = node;
                fragment.parameter = fringe.parameter; fragment.x = point.localX; fragment.y = point.localY;
                fragment.fringeError = LC_Interval::hull(0, error.hi());
                m_fragments.push_back(fragment);
            }
        }
        return true;
    }
    bool compare(const std::size_t span, const Fragment& fragment) {
        std::vector<Cell> pending;
        if (!pair() || !reserveProofQueue(pending, 0, 0, m_budget) || !vertices(1)) { return limit(); }
        pending.push_back({{span, 0, 0, LC_Interval::hull(0, 1)}, fragment.parameter, 0});
        while (!pending.empty()) {
            if (!pair()) { return false; }
            const Cell cell = pending.back(); pending.pop_back();
            const unsigned referenceDepth = fragment.kind == CacheWitnessKind::Interior ? cell.referenceDepth : 0;
            if (!m_budget.checkDepth(cell.cache.depth, referenceDepth)) { return limit(); }
            auto proof = proveCachePair(m_data->layout.spans[span], frame(), cell.cache.parameter, cell.reference,
                fragment.kind, fragment.x, fragment.y, fragment.fringeError,
                m_data->threshold, m_data->distance, m_data->floor);
            if (proof.disposition == CachePairDisposition::Invalid) { return fail(CacheBoundsStatus::Ambiguous); }
            if (proof.disposition == CachePairDisposition::Separated) { continue; }
            if (proof.disposition == CachePairDisposition::Within) {
                if (!room(m_data->witnesses) || !vertices(1)) { return false; }
                m_data->witnesses.push_back({cell.cache, fragment.kind, fragment.edge, fragment.occurrence,
                    fragment.node, cell.reference, referenceDepth,
                    LC_Interval::hull(0, std::max(0.0, proof.geometryError.hi())),
                    proof.candidateNodeError, proof.clearance});
                continue;
            }
            if (cell.cache.depth + referenceDepth >= m_budget.depthLimit()) {
                return limit();
            }
            const double candidateSize = subdivisionSize(proof.candidate);
            bool splitCache = fragment.kind != CacheWitnessKind::Interior ||
                candidateSize >= subdivisionSize(proof.reference);
            if (splitCache && !canSplit(cell.cache)) {
                if (fragment.kind != CacheWitnessKind::Interior || !canSplit(cell.reference)) { return fail(CacheBoundsStatus::Ambiguous); }
                splitCache = false;
            } else if (!splitCache && !canSplit(cell.reference)) {
                if (!canSplit(cell.cache)) { return fail(CacheBoundsStatus::Ambiguous); }
                splitCache = true;
            }
            if (!queueSubdivision(cell, splitCache, pending, m_budget)) { return limit(); }
        }
        return true;
    }
    bool compareAll() {
        for (std::size_t span = 0; span < m_data->layout.spanCount(); ++span) {
            if (!pair()) { return false; }
            for (const auto& fragment : m_fragments) { if (!compare(span, fragment)) { return false; } }
        }
        return true;
    }
    bool covered() {
        const auto inSpan = [](const auto& witness, std::size_t span) { return witness.cache.span == span; };
        if (spansCovered(m_data->layout.spanCount(), m_data->witnesses, m_budget, inSpan)) { return true; }
        return m_budget.status() == BudgetStatus::Ok ? fail(CacheBoundsStatus::OffCurve) : limit();
    }
    WorkBudget& m_budget;
    std::unique_ptr<CacheBoundsAnalysis::Impl> m_data;
    std::vector<Fragment> m_fragments;
    CacheBoundsStatus m_status = CacheBoundsStatus::Ok;
};

struct CacheLocalTopologyAnalysis::Impl {
    CacheBoundsResult bounds;
    std::vector<CacheLocalTopologyWitness> witnesses;
};

bool reflectCacheDyadicDomain(const CacheDyadicDomain& input, CacheDyadicDomain& output) {
    output = {};
    if (input.depth >= std::numeric_limits<std::size_t>::digits ||
        input.depth >= std::numeric_limits<double>::digits || !finiteInterval(input.parameter) ||
        input.parameter.lo() < 0.0 || input.parameter.hi() > 1.0 ||
        !(input.parameter.lo() < input.parameter.hi())) { return false; }
    const auto endIndex = (std::size_t{1} << input.depth) - 1;
    if (input.index > endIndex) { return false; }
    const double denominator = std::ldexp(1.0, static_cast<int>(input.depth));
    if (input.parameter.lo() != static_cast<double>(input.index) / denominator ||
        input.parameter.hi() != static_cast<double>(input.index + 1) / denominator) { return false; }
    output = input;
    output.index = endIndex - input.index;
    output.parameter = LC_Interval::hull(1.0 - input.parameter.hi(), 1.0 - input.parameter.lo());
    if (!finiteInterval(output.parameter) ||
        output.parameter.lo() != static_cast<double>(output.index) / denominator ||
        output.parameter.hi() != static_cast<double>(output.index + 1) / denominator) {
        output = {};
        return false;
    }
    return true;
}

class CacheLocalTopologyBuilder {
public:
    CacheLocalTopologyBuilder(WorkBudget& budget, const bool reversed, CacheLocalTopologyAnalysis::Impl& data)
        : m_budget{budget}, m_reversed{reversed}, m_data{data}, m_bounds{*data.bounds.analysis},
          m_reference{m_bounds.reference()}, m_frame{m_reference.events().providers().frame()},
          m_threshold{m_bounds.m_impl->threshold}, m_distance{m_bounds.m_impl->distance},
          m_floor{m_bounds.m_impl->floor} {}

    bool run() {
        if (m_budget.status() != BudgetStatus::Ok) { return limit(); }
        if (m_bounds.layout().spanCount() == 0 || m_reference.edges().empty() ||
            !finiteInterval(m_threshold) || !(m_threshold.lo() > 0) || !finiteInterval(m_distance) ||
            !finiteInterval(m_floor)) { return fail(CacheLocalTopologyStatus::Ambiguous); }
        for (std::size_t i = 0; i < m_bounds.layout().spanCount(); ++i) {
            if (!pair()) { return false; }
            const auto span = orientedCacheSpan(m_bounds.layout(), i, m_reversed);
            bool constant = true;
            for (std::size_t control = 1; control <= span.degree; ++control) {
                constant = constant && span.controls[control].x == span.controls[0].x &&
                           span.controls[control].y == span.controls[0].y;
            }
            if (constant) { return fail(CacheLocalTopologyStatus::Topology); }
        }
        for (const auto& witness : m_bounds.witnesses()) {
            if (!pair()) { return false; }
            if (!process(witness)) { return false; }
        }
        return covered();
    }

    CacheLocalTopologyStatus status() const { return m_status; }

private:
    static constexpr std::size_t none = std::size_t(-1);
    enum class Direction { Forward, Backward, Unresolved };
    struct Cell {
        CacheDyadicDomain cache;
        std::size_t normalizedSpan = none;
        LC_Interval reference;
        unsigned referenceDepth = 0;
    };

    bool fail(const CacheLocalTopologyStatus status) { m_status = status; return false; }
    bool limit() { m_budget.latchLimitExceeded(); return fail(CacheLocalTopologyStatus::LimitExceeded); }
    bool pair() { return m_budget.consumePairs(1) || limit(); }
    bool vertices(const std::size_t count) { return m_budget.consumeVertices(count) || limit(); }
    template<typename T> bool room(std::vector<T>& values) {
        return (m_budget.remainingVertices() != 0 && reserveAdditional(values, 1, m_budget)) || limit();
    }
    const ReferenceEventAnalysis& events() const { return m_reference.events(); }

    bool normalize(const CacheBoundsWitness& input, Cell& output) {
        const auto count = m_bounds.layout().spanCount();
        if (input.cache.span >= count) {
            return fail(CacheLocalTopologyStatus::Ambiguous);
        }
        CacheDyadicDomain reflected;
        if (!reflectCacheDyadicDomain(input.cache, reflected)) {
            return fail(CacheLocalTopologyStatus::Ambiguous);
        }
        output.cache = m_reversed ? reflected : input.cache;
        output.normalizedSpan = m_reversed ? count - 1 - input.cache.span : input.cache.span;
        output.reference = input.referenceParameter;
        output.referenceDepth = input.referenceDepth;
        return true;
    }

    bool referenceFragment(const CacheBoundsWitness& witness, const ReferenceFringe*& fringe,
                          const ReferenceNode*& node, LC_Interval& fringeError) {
        fringe = nullptr; node = nullptr; fringeError = LC_Interval::point(0);
        if (witness.edge >= m_reference.edges().size()) { return fail(CacheLocalTopologyStatus::Ambiguous); }
        const auto& edge = m_reference.edges()[witness.edge];
        if (edge.span >= m_reference.spans().size() || edge.start.value >= events().nodes().size() ||
            edge.end.value >= events().nodes().size()) { return fail(CacheLocalTopologyStatus::Ambiguous); }
        const auto& referenceSpan = m_reference.spans()[edge.span];
        if (referenceSpan.visibility != ReferenceVisibility::Visible) { return fail(CacheLocalTopologyStatus::Ambiguous); }
        if (witness.kind == CacheWitnessKind::Interior) {
            if (!finiteInterval(witness.referenceParameter) ||
                witness.referenceParameter.lo() < referenceSpan.interior.lo() ||
                witness.referenceParameter.hi() > referenceSpan.interior.hi() ||
                !(witness.referenceParameter.lo() < witness.referenceParameter.hi())) {
                return fail(CacheLocalTopologyStatus::Ambiguous);
            }
            return true;
        }
        const bool start = witness.kind == CacheWitnessKind::StartFringe;
        const auto expectedOccurrence = start ? referenceSpan.start : referenceSpan.end;
        const auto expectedNode = start ? edge.start : edge.end;
        if (witness.occurrence.value != expectedOccurrence.value || witness.node.value != expectedNode.value ||
            expectedOccurrence.value >= events().occurrences().size() ||
            events().occurrences()[expectedOccurrence.value].role != ReferenceRole::Own ||
            events().occurrences()[expectedOccurrence.value].node.value != expectedNode.value) {
            return fail(CacheLocalTopologyStatus::Ambiguous);
        }
        for (const auto& candidate : m_reference.fringes()) {
            if (!pair()) { return false; }
            if (candidate.occurrence.value != expectedOccurrence.value) { continue; }
            if (fringe) { return fail(CacheLocalTopologyStatus::Ambiguous); }
            fringe = &candidate;
        }
        if (!fringe || fringe->parameter.lo() != witness.referenceParameter.lo() ||
            fringe->parameter.hi() != witness.referenceParameter.hi()) {
            return fail(CacheLocalTopologyStatus::Ambiguous);
        }
        node = &events().nodes()[expectedNode.value];
        const auto separation = sqrt(sqr(fringe->localX - node->localX) + sqr(fringe->localY - node->localY));
        if (!finiteInterval(separation)) { return fail(CacheLocalTopologyStatus::Ambiguous); }
        fringeError = LC_Interval::hull(0, separation.hi());
        return true;
    }

    bool process(const CacheBoundsWitness& witness) {
        Cell initial;
        if (!normalize(witness, initial)) { return false; }
        if (!m_budget.checkDepth(initial.cache.depth, initial.referenceDepth)) { return limit(); }
        const ReferenceFringe* fringe;
        const ReferenceNode* node;
        LC_Interval fringeError;
        if (!referenceFragment(witness, fringe, node, fringeError)) {
            return false;
        }
        if (witness.kind == CacheWitnessKind::Interior) { return processInterior(witness, initial); }
        return processFringe(witness, initial, *fringe, *node, fringeError);
    }

    bool processInterior(const CacheBoundsWitness& seed, const Cell& initial) {
        std::vector<Cell> pending;
        if (!reserveProofQueue(pending, initial.cache.depth, initial.referenceDepth, m_budget) ||
            !vertices(1)) { return limit(); }
        pending.push_back(initial);
        const auto span = orientedCacheSpan(m_bounds.layout(), initial.normalizedSpan, m_reversed);
        while (!pending.empty()) {
            if (!pair()) { return false; }
            const Cell cell = pending.back(); pending.pop_back();
            if (!m_budget.checkDepth(cell.cache.depth, cell.referenceDepth)) { return limit(); }
            const auto proof = proveCachePair(span, m_frame, cell.cache.parameter, cell.reference,
                CacheWitnessKind::Interior, {}, {}, LC_Interval::point(0), m_threshold, m_distance, m_floor);
            if (proof.disposition == CachePairDisposition::Invalid) { return fail(CacheLocalTopologyStatus::Ambiguous); }
            if (proof.disposition == CachePairDisposition::Separated) { continue; }

            Direction candidateDirection = Direction::Unresolved, referenceDirection = Direction::Unresolved;
            LC_Interval candidateProjection, referenceProjection, startError, endError;
            const auto axisX = proof.candidate.endX - proof.candidate.startX;
            const auto axisY = proof.candidate.endY - proof.candidate.startY;
            const auto axisLength = sqr(axisX) + sqr(axisY);
            const bool hasAxis = finiteInterval(axisLength) && axisLength.lo() > 0;
            if (!pair()) { return false; }
            if (hasAxis && !candidateDirectionProof(span, cell.cache.parameter, axisX, axisY,
                                                     candidateDirection, candidateProjection)) {
                return m_status == CacheLocalTopologyStatus::LimitExceeded ? false :
                    fail(CacheLocalTopologyStatus::Ambiguous);
            }
            if (!pair()) { return false; }
            if (hasAxis && !referenceDirectionProof(cell.reference, proof.reference, axisX, axisY,
                                         referenceDirection, referenceProjection)) {
                return m_status == CacheLocalTopologyStatus::LimitExceeded ? false :
                    fail(CacheLocalTopologyStatus::Ambiguous);
            }
            if (!pair()) { return false; }
            if (!endpointError(proof.candidate.startX, proof.candidate.startY,
                               proof.reference.startX, proof.reference.startY, startError)) {
                return fail(CacheLocalTopologyStatus::Ambiguous);
            }
            if (!pair()) { return false; }
            if (!endpointError(proof.candidate.endX, proof.candidate.endY,
                               proof.reference.endX, proof.reference.endY, endError)) {
                return fail(CacheLocalTopologyStatus::Ambiguous);
            }
            if (!pair()) { return false; }
            const bool endpointsPaired = startError.hi() <= m_threshold.lo() &&
                endError.hi() <= m_threshold.lo();
            const bool startPairingImpossible = startError.lo() > m_threshold.hi();
            const bool endPairingImpossible = endError.lo() > m_threshold.hi();
            if (startPairingImpossible || endPairingImpossible) { continue; }
            if (!pair()) { return false; }
            if (proof.disposition == CachePairDisposition::Within && endpointsPaired &&
                candidateDirection == Direction::Forward && referenceDirection == Direction::Forward) {
                if (!room(m_data.witnesses) || !vertices(1)) { return false; }
                CacheLocalTopologyWitness local;
                local.cache = cell.cache; local.normalizedSpan = cell.normalizedSpan;
                local.kind = CacheWitnessKind::Interior; local.edge = seed.edge;
                local.referenceParameter = cell.reference;
                local.referenceDepth = cell.referenceDepth;
                local.startEndpointError = startError; local.endEndpointError = endError;
                local.candidateDerivativeProjection = candidateProjection;
                local.referenceDerivativeProjection = referenceProjection;
                local.clearanceLowerBound = proof.clearance;
                m_data.witnesses.push_back(std::move(local));
                continue;
            }
            if (cell.cache.depth + cell.referenceDepth >= m_budget.depthLimit()) {
                return limit();
            }
            if (!subdivide(cell, proof, candidateDirection, referenceDirection, pending)) { return false; }
        }
        return true;
    }

    bool processFringe(const CacheBoundsWitness& seed, const Cell& cell, const ReferenceFringe& fringe,
                       const ReferenceNode& node, const LC_Interval& fringeError) {
        const auto span = orientedCacheSpan(m_bounds.layout(), cell.normalizedSpan, m_reversed);
        const bool atStart = seed.kind == CacheWitnessKind::StartFringe;
        if ((atStart && cell.cache.parameter.lo() != 0.0) ||
            (!atStart && cell.cache.parameter.hi() != 1.0)) {
            return true;
        }
        const double parameter = atStart ? 0.0 : 1.0;
        const auto endpointParameter = LC_Interval::point(parameter);
        if (!pair()) { return false; }
        const auto proof = proveCachePair(span, m_frame, endpointParameter, fringe.parameter,
            seed.kind, node.localX, node.localY, fringeError, m_threshold, m_distance, m_floor);
        if (proof.disposition == CachePairDisposition::Invalid) { return fail(CacheLocalTopologyStatus::Ambiguous); }
        if (proof.disposition == CachePairDisposition::Separated) { return true; }
        if (proof.disposition != CachePairDisposition::Within) { return fail(CacheLocalTopologyStatus::Ambiguous); }
        Direction candidateDirection = Direction::Unresolved, referenceDirection = Direction::Unresolved;
        LC_Interval candidateProjection, referenceProjection;
        LC_Interval axisX, axisY;
        if (!oneSidedReferenceAxis(seed, atStart, axisX, axisY)) {
            return m_status == CacheLocalTopologyStatus::LimitExceeded ? false :
                fail(CacheLocalTopologyStatus::Ambiguous);
        }
        const auto axisLength = sqr(axisX) + sqr(axisY);
        if (!finiteInterval(axisLength) || !(axisLength.lo() > 0)) {
            return fail(CacheLocalTopologyStatus::Ambiguous);
        }
        if (!pair()) { return false; }
        if (!candidateFringeDirectionProof(span, cell.cache.parameter, atStart, axisX, axisY,
                                           candidateDirection, candidateProjection)) {
            return m_status == CacheLocalTopologyStatus::LimitExceeded ? false :
                fail(CacheLocalTopologyStatus::Ambiguous);
        }
        if (!referenceFringeDirectionProof(fringe, axisX, axisY, referenceDirection, referenceProjection)) {
            return m_status == CacheLocalTopologyStatus::LimitExceeded ? false :
                fail(CacheLocalTopologyStatus::Ambiguous);
        }
        if (!pair()) { return false; }
        const bool certifiedOppositeSides = candidateDirection != Direction::Unresolved &&
            referenceDirection != Direction::Unresolved &&
            ((candidateDirection == Direction::Backward && referenceDirection == Direction::Forward) ||
             (candidateDirection == Direction::Forward && referenceDirection == Direction::Backward));
        if (proof.disposition == CachePairDisposition::Within && certifiedOppositeSides) {
            return true;
        }
        if (candidateDirection == Direction::Backward || referenceDirection == Direction::Backward) {
            return fail(CacheLocalTopologyStatus::Ambiguous);
        }
        if (candidateDirection != Direction::Forward || referenceDirection != Direction::Forward) {
            return fail(CacheLocalTopologyStatus::Ambiguous);
        }
        if (!room(m_data.witnesses) || !vertices(1)) { return false; }
        CacheLocalTopologyWitness local;
        local.cache = cell.cache; local.normalizedSpan = cell.normalizedSpan; local.kind = seed.kind;
        local.edge = seed.edge; local.occurrence = seed.occurrence; local.node = seed.node;
        local.referenceParameter = fringe.parameter;
        local.referenceDepth = cell.referenceDepth;
        local.startEndpointError = atStart ? proof.candidateNodeError : LC_Interval::point(0);
        local.endEndpointError = atStart ? LC_Interval::point(0) : proof.candidateNodeError;
        local.candidateDerivativeProjection = candidateProjection;
        local.referenceDerivativeProjection = referenceProjection;
        local.clearanceLowerBound = proof.clearance; local.candidateAtStart = atStart;
        m_data.witnesses.push_back(std::move(local));
        return true;
    }

    static bool endpointError(const LC_Interval& ax, const LC_Interval& ay, const LC_Interval& bx,
                              const LC_Interval& by, LC_Interval& error) {
        error = sqrt(sqr(ax - bx) + sqr(ay - by));
        return finiteInterval(error);
    }

    bool candidateDirectionProof(const CacheSpan& span, const LC_Interval& parameter,
                                 const LC_Interval& axisX, const LC_Interval& axisY,
                                 Direction& direction,
                                 LC_Interval& projection) {
        direction = Direction::Unresolved; projection = {};
        const auto axisLength = sqr(axisX) + sqr(axisY);
        if (!finiteInterval(axisLength) || !(axisLength.lo() > 0)) { return true; }
        const auto classify = [&](const std::array<CacheBezierPoint, 4>& derivatives,
                                  const std::size_t derivativeDegree, Direction& result,
                                  LC_Interval& range) {
            bool nonnegative = true, nonpositive = true, positive = false, negative = false;
            double low = std::numeric_limits<double>::infinity();
            double high = -std::numeric_limits<double>::infinity();
            for (std::size_t i = 0; i <= derivativeDegree; ++i) {
                const bool zeroVector = derivatives[i].x.lo() == 0 && derivatives[i].x.hi() == 0 &&
                    derivatives[i].y.lo() == 0 && derivatives[i].y.hi() == 0;
                const auto value = zeroVector ? LC_Interval::point(0) :
                    derivatives[i].x * axisX + derivatives[i].y * axisY;
                if (!finiteInterval(value)) { return false; }
                low = std::min(low, value.lo()); high = std::max(high, value.hi());
                nonnegative = nonnegative && value.lo() >= 0;
                nonpositive = nonpositive && value.hi() <= 0;
                positive = positive || value.lo() > 0;
                negative = negative || value.hi() < 0;
            }
            range = LC_Interval::hull(low, high);
            if (span.degree == 1) {
                if (range.lo() > 0) { result = Direction::Forward; }
                else if (range.hi() < 0) { result = Direction::Backward; }
            } else if (nonnegative && positive) { result = Direction::Forward; }
            else if (nonpositive && negative) { result = Direction::Backward; }
            return true;
        };

        std::array<CacheBezierPoint, 4> derivatives;
        std::size_t derivativeDegree = 0;
        if (!pair()) { return false; }
        if (!cacheDerivativeControlsInFrame(span, m_frame, parameter.lo(), parameter.hi(), derivatives,
                                            derivativeDegree) ||
            !classify(derivatives, derivativeDegree, direction, projection)) { return false; }
        return true;
    }

    bool referenceDirectionProof(const LC_Interval& parameter, const CurveChordBounds& reference,
                                 const LC_Interval& axisX, const LC_Interval& axisY,
                                 Direction& direction, LC_Interval& projection) {
        direction = Direction::Unresolved; projection = {};
        const auto axisLength = sqr(axisX) + sqr(axisY);
        if (!finiteInterval(axisLength) || !(axisLength.lo() > 0)) { return true; }
        LC_CurveJetBounds jet;
        if (!pair()) { return false; }
        if (!m_frame.boundOffsetJet(parameter.lo(), parameter.hi(), jet)) { return true; }
        projection = jet.dx * axisX + jet.dy * axisY;
        if (!finiteInterval(projection)) { return true; }
        if (!pair()) { return false; }
        const auto start = reference.startX * axisX + reference.startY * axisY;
        const auto end = reference.endX * axisX + reference.endY * axisY;
        if (!finiteInterval(start) || !finiteInterval(end)) { return true; }
        if (axisLength.lo() > 0 &&
            (projection.lo() > 0 || (projection.lo() >= 0 && end.lo() > start.hi()))) {
            direction = Direction::Forward;
        } else if (axisLength.lo() > 0 &&
                   (projection.hi() < 0 || (projection.hi() <= 0 && start.lo() > end.hi()))) {
            direction = Direction::Backward;
        }
        return true;
    }

    bool oneSidedReferenceAxis(const CacheBoundsWitness& seed, const bool atStart,
                               LC_Interval& axisX, LC_Interval& axisY) {
        axisX = axisY = {};
        if (seed.edge >= m_reference.edges().size()) { return false; }
        const auto& edge = m_reference.edges()[seed.edge];
        if (edge.span >= m_reference.spans().size()) { return false; }
        const auto& span = m_reference.spans()[edge.span];
        const double quarter = (span.interior.hi() - span.interior.lo()) / 4.0;
        const double a = atStart ? span.interior.lo() : span.interior.hi() - quarter;
        const double b = atStart ? span.interior.lo() + quarter : span.interior.hi();
        if (!(a < b)) { return true; }
        CurveChordBounds axis;
        if (!pair()) { return false; }
        if (!boundReferenceChord(m_frame, a, b, axis)) { return false; }
        axisX = axis.endX - axis.startX; axisY = axis.endY - axis.startY;
        return finiteInterval(axisX) && finiteInterval(axisY);
    }

    bool candidateFringeDirectionProof(const CacheSpan& span, const LC_Interval& domain,
                                       const bool atStart, const LC_Interval& axisX,
                                       const LC_Interval& axisY, Direction& direction,
                                       LC_Interval& projection) {
        direction = Direction::Unresolved; projection = {};
        const auto axisLength = sqr(axisX) + sqr(axisY);
        if (!finiteInterval(axisLength) || !(axisLength.lo() > 0)) { return true; }
        std::array<CacheBezierPoint, 4> derivatives;
        std::size_t derivativeDegree = 0;
        if (!pair()) { return false; }
        if (!cacheDerivativeControlsInFrame(span, m_frame, domain.lo(), domain.hi(), derivatives,
                                            derivativeDegree)) { return false; }
        for (std::size_t offset = 0; offset <= derivativeDegree; ++offset) {
            const auto i = atStart ? offset : derivativeDegree - offset;
            const bool zeroVector = derivatives[i].x.lo() == 0 && derivatives[i].x.hi() == 0 &&
                derivatives[i].y.lo() == 0 && derivatives[i].y.hi() == 0;
            const auto value = zeroVector ? LC_Interval::point(0) :
                derivatives[i].x * axisX + derivatives[i].y * axisY;
            if (!finiteInterval(value)) { return false; }
            if (value.lo() == 0 && value.hi() == 0) { continue; }
            if (value.lo() > 0) { direction = Direction::Forward; projection = value; }
            else if (value.hi() < 0) { direction = Direction::Backward; projection = value; }
            break;
        }
        return true;
    }

    bool referenceFringeDirectionProof(const ReferenceFringe& fringe, const LC_Interval& axisX,
                                       const LC_Interval& axisY, Direction& direction,
                                       LC_Interval& projection) {
        direction = Direction::Unresolved; projection = {};
        const auto axisLength = sqr(axisX) + sqr(axisY);
        if (!finiteInterval(axisLength) || !(axisLength.lo() > 0)) { return true; }
        LC_CurveJetBounds jet;
        if (!pair()) { return false; }
        if (!m_frame.boundOffsetJet(fringe.parameter.lo(), fringe.parameter.hi(), jet)) { return false; }
        projection = jet.dx * axisX + jet.dy * axisY;
        if (!finiteInterval(projection)) { return true; }
        if (projection.lo() > 0) { direction = Direction::Forward; }
        else if (projection.hi() < 0) { direction = Direction::Backward; }
        return true;
    }

    bool subdivide(const Cell& cell, const CachePairCertificate& proof, const Direction candidateDirection,
                   const Direction referenceDirection, std::vector<Cell>& pending) {
        if (!pair()) { return false; }
        bool splitCache = false;
        if (candidateDirection == Direction::Unresolved && referenceDirection != Direction::Unresolved) {
            splitCache = true;
        } else if (referenceDirection == Direction::Unresolved && candidateDirection != Direction::Unresolved) {
            splitCache = false;
        } else {
            splitCache = subdivisionSize(proof.candidate) >= subdivisionSize(proof.reference);
        }
        const bool canCache = cell.cache.depth < m_budget.depthLimit() && canSplit(cell.cache);
        const bool canReference = cell.referenceDepth < m_budget.depthLimit() && canSplit(cell.reference);
        if (splitCache && !canCache) { splitCache = false; }
        else if (!splitCache && !canReference) { splitCache = true; }
        if ((splitCache && !canCache) || (!splitCache && !canReference)) { return limit(); }
        if (cell.cache.depth > m_budget.depthLimit() ||
            cell.referenceDepth >= m_budget.depthLimit() - cell.cache.depth) { return limit(); }
        return queueSubdivision(cell, splitCache, pending, m_budget) || limit();
    }

    bool covered() {
        const auto interior = [](const auto& witness, std::size_t span) {
            return witness.kind == CacheWitnessKind::Interior && witness.normalizedSpan == span;
        };
        if (spansCovered(m_bounds.layout().spanCount(), m_data.witnesses, m_budget, interior)) { return true; }
        return m_budget.status() == BudgetStatus::Ok ? fail(CacheLocalTopologyStatus::Topology) : limit();
    }

    WorkBudget& m_budget;
    bool m_reversed;
    CacheLocalTopologyAnalysis::Impl& m_data;
    const CacheBoundsAnalysis& m_bounds;
    const ReferenceComponentAnalysis& m_reference;
    const ReferenceFrame& m_frame;
    LC_Interval m_threshold, m_distance, m_floor;
    CacheLocalTopologyStatus m_status = CacheLocalTopologyStatus::Ok;
};

CacheBoundsAnalysis::CacheBoundsAnalysis(std::unique_ptr<Impl> impl) : m_impl{std::move(impl)} {}
CacheBoundsAnalysis::~CacheBoundsAnalysis() = default;
const CacheLayoutResult& CacheBoundsAnalysis::layout() const noexcept { return m_impl->layout; }
const ReferenceComponentAnalysis& CacheBoundsAnalysis::reference() const noexcept { return *m_impl->reference; }
const std::vector<CacheBoundsWitness>& CacheBoundsAnalysis::witnesses() const noexcept { return m_impl->witnesses; }
CacheBoundsResult analyseCacheBounds(const RS_SplineData& cache, const RS_EllipseData& basis, const double distance,
                                    const double worldTolerance, WorkBudget& budget) {
    return CacheBoundsBuilder::run(cache, basis, distance, worldTolerance, budget);
}

CacheLocalTopologyAnalysis::CacheLocalTopologyAnalysis(std::unique_ptr<Impl> impl) : m_impl{std::move(impl)} {}
CacheLocalTopologyAnalysis::~CacheLocalTopologyAnalysis() = default;
const CacheBoundsResult& CacheLocalTopologyAnalysis::bounds() const noexcept { return m_impl->bounds; }
const std::vector<CacheLocalTopologyWitness>& CacheLocalTopologyAnalysis::witnesses() const noexcept {
    return m_impl->witnesses;
}

CacheLocalTopologyResult analyseCacheTopologyLocally(const RS_SplineData& cache,
                                                    const LC_EllipseOffsetDefinition& definition,
                                                    const double worldTolerance, WorkBudget& budget) {
    CacheLocalTopologyResult out;
    const auto finish = [&]() { out.work = budget.consumed(); return std::move(out); };
    if (budget.status() != BudgetStatus::Ok) {
        out.status = budget.status() == BudgetStatus::LimitExceeded ? CacheLocalTopologyStatus::LimitExceeded :
            CacheLocalTopologyStatus::InvalidInput;
        return finish();
    }
    if (!std::isfinite(definition.distance) || definition.distance == 0 ||
        !std::isfinite(worldTolerance) || !(worldTolerance > 0)) {
        out.status = CacheLocalTopologyStatus::InvalidInput;
        return finish();
    }
    const double signedDistance = definition.towardCentre ? -std::abs(definition.distance) :
        std::abs(definition.distance);
    auto bounds = analyseCacheBounds(cache, definition.basis, signedDistance, worldTolerance, budget);
    out.boundsStatus = bounds.status; out.referenceStatus = bounds.referenceStatus;
    out.referenceReason = bounds.referenceReason; out.eventReason = bounds.eventReason;
    if (bounds.status != CacheBoundsStatus::Ok || !bounds.analysis) {
        switch (bounds.status) {
        case CacheBoundsStatus::InvalidInput:
        case CacheBoundsStatus::InvalidLayout: out.status = CacheLocalTopologyStatus::InvalidInput; break;
        case CacheBoundsStatus::ReferenceRefusal: out.status = CacheLocalTopologyStatus::BoundsRefusal; break;
        case CacheBoundsStatus::OffCurve: out.status = CacheLocalTopologyStatus::Topology; break;
        case CacheBoundsStatus::Ambiguous: out.status = CacheLocalTopologyStatus::Ambiguous; break;
        case CacheBoundsStatus::LimitExceeded: out.status = CacheLocalTopologyStatus::LimitExceeded; break;
        case CacheBoundsStatus::Ok: out.status = CacheLocalTopologyStatus::Ambiguous; break;
        }
        return finish();
    }
    if (!budget.consumeVertices(1)) {
        budget.latchLimitExceeded(); out.status = CacheLocalTopologyStatus::LimitExceeded;
        return finish();
    }
    auto data = std::make_unique<CacheLocalTopologyAnalysis::Impl>();
    data->bounds = std::move(bounds);
    CacheLocalTopologyBuilder builder{budget, definition.cacheReversed, *data};
    if (!builder.run()) {
        out.status = builder.status();
        return finish();
    }
    if (!budget.consumeVertices(1)) {
        budget.latchLimitExceeded(); out.status = CacheLocalTopologyStatus::LimitExceeded;
        return finish();
    }
    out.analysis.reset(new CacheLocalTopologyAnalysis{std::move(data)});
    out.status = CacheLocalTopologyStatus::Ok;
    return finish();
}

} // namespace LC_EllipseOffsetGeometry
