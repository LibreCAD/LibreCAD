/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// The proof-only (strict) intersection solver and its certified intersection sessions.

#include "lc_curveintersectiondetail.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <tuple>
#include <utility>

using namespace LC_CurveIntersectionDetail;

namespace {

/** Proof-only policy is separate so ordinary tolerance-based behavior is unchanged. */
class StrictSolver {
public:
    StrictSolver(const LC_ParametricCurves& curves, const LC_IntersectionOptions& options,
                 const bool retained = false, const LC_IntersectionWorkStats& initialWork = {})
        : m_curves{curves}, m_options{options}, m_retained{retained},
          m_work{initialWork}, m_rootDepthLimit{options.maxDepth} {
    }

    LC_IntersectionResult run(LC_IntersectionWorkStats* workOnExit = nullptr) {
        struct ReportWork {
            const LC_IntersectionWorkStats& work;
            LC_IntersectionWorkStats* output;
            ~ReportWork() { if (output) { *output = work; } }
        } report{m_work, workOnExit};
        if (validate() && prepare()) {
            std::vector<std::pair<std::size_t, std::size_t>> candidates;
            if (candidatePairs(candidates)) {
                for (const auto& [i, j] : candidates) {
                    const auto& a = m_leaves[i];
                    const auto& b = m_leaves[j];
                    if (!solve(domain(a.segment, a.parameter, b.segment, b.parameter), i, j)) {
                        break;
                    }
                }
            }
            if (good()) {
                order();
            }
        }
        LC_IntersectionResult result;
        result.status = m_status;
        result.work = m_work;
        result.hasFailureDomain = m_hasFailureDomain;
        result.failureDomain = m_failureDomain;
        result.failureDepth = m_failureDepth;
        if (good()) {
            if (m_retained) {
                for (auto& root : m_roots) {
                    root.issuedEvent = root.snapshot.event;
                }
                m_issued = true;
            } else {
                result.intersections = std::move(m_events);
            }
        }
        return result;
    }

    std::size_t rootCount() const {
        return m_status == LC_IntersectionStatus::InvalidInput ? 0 : m_roots.size();
    }
    std::optional<LC_CertifiedRootSnapshot> snapshot(const std::size_t index) const {
        if (index >= rootCount()) {
            return std::nullopt;
        }
        return m_roots[index].snapshot;
    }
    const LC_IntersectionWorkStats& work() const { return m_work; }
    bool hasValidProofs() const noexcept { return m_status != LC_IntersectionStatus::InvalidInput; }

    LC_CertifiedContractionResult contract(const std::size_t index, const LC_CertifiedContractionAllowance& allowance,
                                          LC_IntersectionWorkStats* workOnExit) {
        LC_CertifiedContractionResult result;
        struct ReportWork {
            const LC_IntersectionWorkStats& work;
            LC_IntersectionWorkStats* output;
            ~ReportWork() { if (output) { *output = work; } }
        } report{result.work, workOnExit};
        if (m_status != LC_IntersectionStatus::Ok) {
            result.status = m_status;
            return result;
        }
        m_callWork = &result.work;
        m_callPairLimit = std::min(allowance.remainingPairs, m_options.maxBoxPairs - m_work.totalBoxPairs);
        m_callItemLimit = std::min(allowance.remainingItems, m_options.maxGeneratedItems - m_work.generatedItems);
        m_callOrderingLimit = std::min(allowance.remainingOrderingComparisons,
            m_options.maxOrderingComparisons - m_work.orderingComparisons);
        m_rootDepthLimit = std::min(allowance.absoluteRootDepth, m_options.maxDepth);
        struct ResetCall {
            LC_IntersectionWorkStats*& ledger;
            unsigned& depthLimit;
            unsigned originalDepth;
            ~ResetCall() { ledger = nullptr; depthLimit = originalDepth; }
        } reset{m_callWork, m_rootDepthLimit, m_options.maxDepth};
        try {
            bool changed = false;
            if (shrink(index, changed, 0, false)) {
                result.status = changed ? LC_IntersectionStatus::Ok : LC_IntersectionStatus::AmbiguousTopology;
                if (changed) {
                    result.snapshot = m_roots[index].snapshot;
                }
            } else {
                result.status = m_status;
            }
            // Ambiguity is call-local. Provider/proof invalidity and resource exhaustion remain terminal/sticky.
            if (m_status == LC_IntersectionStatus::AmbiguousTopology) {
                m_status = LC_IntersectionStatus::Ok;
            }
        } catch (...) {
            // A provider that throws is no longer a usable certificate source; retain diagnostics, not credentials.
            m_status = LC_IntersectionStatus::InvalidInput;
            throw;
        }
        return result;
    }

private:
    struct Root {
        LC_CertifiedRootSnapshot snapshot;
        LC_ParametricIntersection issuedEvent{};
    };
    enum class LeafProof { IntervalProjection, AnalyticInjectivity };
    struct Piece {
        std::size_t segment;
        LC_Interval parameter;
        Bounds bounds;
        LeafProof proof;
    };
    struct Cell {
        LC_IntersectionDomain box;
        unsigned depth;
    };
    struct Inclusion {
        enum class Kind { Undecided, Excluded, Unique };
        Kind kind{Kind::Undecided};
        LC_IntersectionDomain proofDomain;
        LC_Interval a;
        LC_Interval b;
    };

    bool good() const { return m_status == LC_IntersectionStatus::Ok; }
    bool fail(const LC_IntersectionStatus status) {
        m_status = status;
        return false;
    }
    static bool finite(const LC_Interval& value) {
        return value.isValid() && std::isfinite(value.lo()) && std::isfinite(value.hi());
    }
    static bool includes(const LC_Interval& outer, const LC_Interval& inner) {
        return finite(outer) && finite(inner) && outer.lo() <= inner.lo() && inner.hi() <= outer.hi();
    }
    static bool overlaps(const LC_Interval& a, const LC_Interval& b) {
        return a.lo() <= b.hi() && b.lo() <= a.hi();
    }
    static bool samePoint(const LC_Interval& a, const LC_Interval& b) {
        return a.lo() == a.hi() && b.lo() == b.hi() && a.lo() == b.lo();
    }
    static double centre(const LC_Interval& value) {
        const double width = value.hi() - value.lo();
        const double result = std::isfinite(width) ? value.lo() + 0.5 * width :
            0.5 * value.lo() + 0.5 * value.hi();
        return std::clamp(result, value.lo(), value.hi());
    }
    static LC_IntersectionDomain domain(const std::size_t a, const LC_Interval& ta,
                                        const std::size_t b, const LC_Interval& tb) {
        return {a, b, ta, tb};
    }
    bool canGenerate(const std::size_t count, const bool reserveSeeds = true) {
        const auto remaining = m_options.maxGeneratedItems - m_work.generatedItems;
        const auto seeds = reserveSeeds ? m_remainingSeeds : 0;
        if (seeds > remaining || count > remaining - seeds ||
            (m_callWork && count > m_callItemLimit - m_callWork->generatedItems)) {
            return fail(LC_IntersectionStatus::LimitExceeded);
        }
        return true;
    }
    bool generate(const std::size_t count, const bool reserveSeeds = true) {
        if (!canGenerate(count, reserveSeeds)) { return false; }
        m_work.generatedItems += count;
        if (m_callWork) {
            m_callWork->generatedItems += count;
        }
        return true;
    }
    bool canConsume() {
        if (m_work.totalBoxPairs >= m_options.maxBoxPairs ||
            (m_callWork && m_callWork->totalBoxPairs >= m_callPairLimit)) {
            return fail(LC_IntersectionStatus::LimitExceeded);
        }
        return true;
    }
    bool consume(std::size_t& counter) {
        if (!canConsume()) { return false; }
        ++counter;
        ++m_work.totalBoxPairs;
        if (m_callWork) {
            ++m_callWork->totalBoxPairs;
            // Public contraction reuses this core's certificate examinations only.
            ++m_callWork->certificateBoxPairs;
        }
        return true;
    }
    bool certificate() {
        // Pair and record limits are checked together, before either debit or the callback.
        return canConsume() && canGenerate(1) && consume(m_work.certificateBoxPairs) && generate(1);
    }
    bool compare() {
        if (m_work.orderingComparisons >= m_options.maxOrderingComparisons ||
            (m_callWork && m_callWork->orderingComparisons >= m_callOrderingLimit)) {
            return fail(LC_IntersectionStatus::LimitExceeded);
        }
        ++m_work.orderingComparisons;
        if (m_callWork) { ++m_callWork->orderingComparisons; }
        return true;
    }
    template<typename T>
    bool reserveAdditional(std::vector<T>& values, const std::size_t count) {
        if (count > values.max_size() - values.size()) {
            return fail(LC_IntersectionStatus::LimitExceeded);
        }
        const auto required = values.size() + count;
        if (required > values.capacity()) {
            const auto growth = values.capacity() <= values.max_size() / 2 ?
                2 * values.capacity() : values.max_size();
            values.reserve(std::max(required, growth));
        }
        return true;
    }
    template<typename T, typename Less>
    bool heapSort(std::vector<T>& values, const std::size_t first, const std::size_t last, Less less) {
        const auto size = last - first;
        const auto sift = [&](std::size_t root, const std::size_t end) {
            while (root < end / 2) {
                auto child = 2 * root + 1;
                if (child + 1 < end) {
                    if (!compare()) { return false; }
                    if (less(values[first + child], values[first + child + 1])) { ++child; }
                }
                if (!compare()) { return false; }
                if (!less(values[first + root], values[first + child])) { break; }
                std::swap(values[first + root], values[first + child]);
                root = child;
            }
            return true;
        };
        if (size < 2) { return true; }
        for (auto root = size / 2; root != 0;) {
            if (!sift(--root, size)) { return false; }
        }
        for (auto end = size; end > 1;) {
            std::swap(values[first], values[first + --end]);
            if (!sift(0, end)) { return false; }
        }
        return true;
    }
    std::size_t eventCount() const { return m_retained ? m_roots.size() : m_events.size(); }
    LC_ParametricIntersection& eventAt(const std::size_t index) {
        return m_retained ? m_roots[index].snapshot.event : m_events[index];
    }
    bool appendEvent(const LC_ParametricIntersection& event, const LC_Interval& x, const LC_Interval& y) {
        if (!m_retained) {
            m_events.push_back(event);
        } else {
            if (m_roots.size() == m_roots.max_size() || !generate(1)) {
                return fail(LC_IntersectionStatus::LimitExceeded);
            }
            m_roots.push_back({{event, x, y, 0}, {}});
        }
        return true;
    }
    bool reserveEvent() {
        if (!canGenerate(m_retained ? 2 : 1)) { return false; }
        return m_retained ? reserveAdditional(m_roots, 1) : reserveAdditional(m_events, 1);
    }
    bool validate() {
        if (!(m_options.tolerance > 0.0) || !std::isfinite(m_options.tolerance) ||
            m_options.maxGeneratedItems == 0 || !std::isfinite(m_options.strictProofDomainPadding) ||
            m_options.strictProofDomainPadding < 0 || m_options.strictProofDomainPadding > 0.25) {
            return fail(LC_IntersectionStatus::InvalidInput);
        }
        m_sourceSegments = &m_curves.segments();
        const auto& m_segments = *m_sourceSegments;
        const std::size_t branches = m_curves.branchCount();
        if (branches == 0 || m_segments.empty()) { return fail(LC_IntersectionStatus::InvalidInput); }
        // Bound branch/segment-dependent work before any preparation allocation.
        const auto remaining = m_options.maxGeneratedItems - m_work.generatedItems;
        if (branches > remaining || m_segments.size() > remaining || m_segments.size() > m_options.maxLeaves) {
            return fail(LC_IntersectionStatus::LimitExceeded);
        }
        m_remainingSeeds = m_segments.size();
        for (std::size_t i = 0; i < m_segments.size(); ++i) {
            ++m_work.validationSegmentVisits;
            const auto& segment = m_segments[i];
            if (segment.branch >= branches || !std::isfinite(segment.t0) || !std::isfinite(segment.t1) ||
                !(segment.t0 < segment.t1) || (i == 0 && segment.branch != 0)) {
                return fail(LC_IntersectionStatus::InvalidInput);
            }
            if (i != 0) {
                const auto& previous = m_segments[i - 1];
                if ((segment.branch == previous.branch && segment.t0 != previous.t1) ||
                    (segment.branch != previous.branch && segment.branch != previous.branch + 1)) {
                    return fail(LC_IntersectionStatus::InvalidInput);
                }
            }
            if (i == 0 || segment.branch != m_segments[i - 1].branch) {
                ++m_work.validationNextCalls;
                const auto next = m_curves.next(segment.branch);
                if (next < -1 || (next >= 0 && static_cast<std::size_t>(next) >= branches)) {
                    return fail(LC_IntersectionStatus::InvalidInput);
                }
            }
        }
        return m_segments.back().branch == branches - 1 || fail(LC_IntersectionStatus::InvalidInput);
    }
    bool bound(const std::size_t segment, const LC_Interval& parameter, Bounds& out) {
        out = {};
        if (!m_curves.bound(segment, parameter.lo(), parameter.hi(), out.x, out.y, out.dx, out.dy) ||
            !finite(out.x) || !finite(out.y) || !finite(out.dx) || !finite(out.dy)) {
            return fail(LC_IntersectionStatus::InvalidInput);
        }
        return true;
    }
    static bool projection(const Bounds& bounds) {
        return hasStrictProjection(bounds.dx, bounds.dy);
    }
    static bool disjoint(const Bounds& a, const Bounds& b) {
        return a.x.hi() < b.x.lo() || b.x.hi() < a.x.lo() || a.y.hi() < b.y.lo() || b.y.hi() < a.y.lo();
    }
    bool prepare() {
        const auto& m_segments = *m_sourceSegments;
        for (std::size_t segment = 0; segment < m_segments.size(); ++segment) {
            struct Pending { LC_Interval parameter; unsigned depth; };
            const auto& source = m_segments[segment];
            std::vector<Pending> pending;
            if (!reserveAdditional(pending, 1) || !generate(1, false)) {
                return false;
            }
            --m_remainingSeeds;
            pending.push_back({LC_Interval::hull(source.t0, source.t1), 0});
            for (const double t : {source.t0, centre(LC_Interval::hull(source.t0, source.t1)), source.t1}) {
                Bounds point;
                RS_Vector p;
                RS_Vector d;
                if (!bound(segment, LC_Interval::point(t), point)) {
                    return false;
                }
                if (!m_curves.evaluate(segment, t, p, d) || !isFinite(p) || !isFinite(d) || p.z != 0.0 || d.z != 0.0) {
                    return fail(LC_IntersectionStatus::InvalidInput);
                }
            }
            while (!pending.empty()) {
                const Pending item = pending.back();
                pending.pop_back();
                m_work.deepestPreparation = std::max(m_work.deepestPreparation, item.depth);
                Bounds bounds;
                if (!bound(segment, item.parameter, bounds)) {
                    return false;
                }
                bool injective = projection(bounds);
                LeafProof proof = LeafProof::IntervalProjection;
                if (!injective) {
                    if (!certificate()) { return false; }
                    const auto analytic = m_curves.certifyInjective(segment, item.parameter);
                    if (analytic.available) {
                        if (analytic.segment != segment || !includes(analytic.parameter, item.parameter) ||
                            !includes(LC_Interval::hull(source.t0, source.t1), analytic.parameter)) {
                            return fail(LC_IntersectionStatus::InvalidInput);
                        }
                        injective = true;
                        proof = LeafProof::AnalyticInjectivity;
                    }
                }
                if (injective) {
                    if (m_leaves.size() >= m_options.maxLeaves || !canGenerate(1) ||
                        !reserveAdditional(m_leaves, 1) || !generate(1)) {
                        return fail(LC_IntersectionStatus::LimitExceeded);
                    }
                    m_leaves.push_back({segment, item.parameter, bounds, proof});
                    ++m_work.generatedLeaves;
                    continue;
                }
                if (item.depth >= m_options.maxLeafDepth) {
                    return fail(LC_IntersectionStatus::LimitExceeded);
                }
                const double middle = centre(item.parameter);
                if (!(item.parameter.lo() < middle && middle < item.parameter.hi())) {
                    return fail(LC_IntersectionStatus::AmbiguousTopology);
                }
                if (!canGenerate(2) || !reserveAdditional(pending, 2) || !generate(2)) {
                    return fail(LC_IntersectionStatus::LimitExceeded);
                }
                pending.push_back({LC_Interval::hull(middle, item.parameter.hi()), item.depth + 1});
                pending.push_back({LC_Interval::hull(item.parameter.lo(), middle), item.depth + 1});
            }
        }
        return true;
    }

    static Bounds united(const Bounds& a, const Bounds& b) {
        return {LC_Interval::hull(a.x, b.x), LC_Interval::hull(a.y, b.y),
                LC_Interval::hull(a.dx, b.dx), LC_Interval::hull(a.dy, b.dy)};
    }
    Bounds range(const std::size_t first, const std::size_t last) const {
        Bounds all = m_leaves[first].bounds;
        std::size_t left = m_leaves.size() + first;
        std::size_t right = m_leaves.size() + last;
        while (left < right) {
            if ((left & 1u) != 0) {
                all = united(all, m_parameterBounds[left++]);
            }
            if ((right & 1u) != 0) {
                all = united(all, m_parameterBounds[--right]);
            }
            left /= 2;
            right /= 2;
        }
        return all;
    }
    bool candidatePairs(std::vector<std::pair<std::size_t, std::size_t>>& pairs) {
        const auto& m_segments = *m_sourceSegments;
        const std::size_t count = m_leaves.size();
        if (count < 2) {
            return true;
        }
        struct Node {
            Bounds bounds;
            std::size_t count;
            std::size_t first;
            std::size_t last;
            std::size_t branch;
            std::size_t leaf;
            std::size_t left{0};
            std::size_t right{0};
            bool single{true};
            bool anchored{false};
        };
        std::vector<Node> nodes;
        std::vector<std::size_t> order;
        if (count > nodes.max_size() || count - 1 > nodes.max_size() - count ||
            count > m_parameterBounds.max_size() / 2 ||
            count > order.max_size() || count > static_cast<std::size_t>(std::numeric_limits<std::ptrdiff_t>::max())) {
            return fail(LC_IntersectionStatus::LimitExceeded);
        }
        // Hierarchy, permutation and range scratch are bounded representations of already admitted leaves.
        nodes.reserve(2 * count - 1);
        order.resize(count);
        m_parameterBounds.resize(2 * count);
        for (std::size_t i = 0; i < count; ++i) {
            order[i] = i;
            m_parameterBounds[count + i] = m_leaves[i].bounds;
        }
        for (std::size_t i = count - 1; i != 0; --i) {
            m_parameterBounds[i] = united(m_parameterBounds[2 * i], m_parameterBounds[2 * i + 1]);
        }
        const auto build = [&](auto&& self, const std::size_t first, const std::size_t last) -> std::size_t {
            const auto& leaf = m_leaves[order[first]];
            Node node{leaf.bounds, last - first, order[first], order[first],
                      m_segments[leaf.segment].branch, order[first]};
            node.anchored = node.branch < m_options.anchoredBranches;
            const std::size_t index = nodes.size();
            nodes.push_back(node);
            if (node.count > 1) {
                double low[2] = {centre(leaf.bounds.x), centre(leaf.bounds.y)};
                double high[2] = {low[0], low[1]};
                // Preserve the adaptive longest-centroid-axis partition, counting its fixed reductions too.
                for (std::size_t i = first + 1; i < last; ++i) {
                    if (!compare()) { return index; }
                    const auto& bounds = m_leaves[order[i]].bounds;
                    const double key[2] = {centre(bounds.x), centre(bounds.y)};
                    low[0] = std::min(low[0], key[0]);
                    if (!compare()) { return index; }
                    high[0] = std::max(high[0], key[0]);
                    if (!compare()) { return index; }
                    low[1] = std::min(low[1], key[1]);
                    if (!compare()) { return index; }
                    high[1] = std::max(high[1], key[1]);
                }
                if (!compare()) { return index; }
                const int axis = 0.5 * high[1] - 0.5 * low[1] > 0.5 * high[0] - 0.5 * low[0] ? 1 : 0;
                if (!heapSort(order, first, last, [&](const auto a, const auto b) {
                        const auto& aa = m_leaves[a].bounds;
                        const auto& bb = m_leaves[b].bounds;
                        return std::make_pair(centre(axis == 0 ? aa.x : aa.y), a) <
                               std::make_pair(centre(axis == 0 ? bb.x : bb.y), b);
                    })) { return index; }
                const std::size_t half = first + node.count / 2;
                nodes[index].left = self(self, first, half);
                if (!good()) { return index; }
                nodes[index].right = self(self, half, last);
                if (!good()) { return index; }
                const auto& left = nodes[nodes[index].left];
                const auto& right = nodes[nodes[index].right];
                nodes[index].bounds = united(left.bounds, right.bounds);
                if (!compare()) { return index; }
                nodes[index].first = std::min(left.first, right.first);
                if (!compare()) { return index; }
                nodes[index].last = std::max(left.last, right.last);
                nodes[index].single = left.single && right.single && left.branch == right.branch;
                nodes[index].anchored = left.anchored || right.anchored;
            }
            return index;
        };
        const std::size_t root = build(build, 0, count);
        if (!good()) { return false; }
        std::array<std::pair<std::size_t, std::size_t>, 2 * std::numeric_limits<std::size_t>::digits + 1> pending;
        std::size_t used = 0;
        const auto push = [&](const std::size_t a, const std::size_t b) {
            if (used == pending.size()) {
                return fail(LC_IntersectionStatus::LimitExceeded);
            }
            pending[used++] = {a, b};
            return true;
        };
        push(root, root);
        while (used != 0) {
            const auto [a, b] = pending[--used];
            const auto& p = nodes[a];
            const auto& q = nodes[b];
            if (a == b) {
                if (!p.anchored || p.count == 1) {
                    continue;
                }
                if (!push(p.right, p.right) || !push(p.left, p.right) || !push(p.left, p.left)) {
                    return false;
                }
                continue;
            }
            if (!consume(m_work.candidateBoxPairs)) {
                return false;
            }
            if (!p.anchored && !q.anchored) {
                ++m_work.bvhUnanchoredPairs;
                continue;
            }
            if (disjoint(p.bounds, q.bounds)) {
                ++m_work.bvhDisjointPairs;
                continue;
            }
            if (p.single && q.single && p.branch == q.branch) {
                if (!compare()) {
                    ++m_work.bvhInterruptedPairs;
                    return false;
                }
                const auto first = std::min(p.first, q.first);
                if (!compare()) {
                    ++m_work.bvhInterruptedPairs;
                    return false;
                }
                const auto last = std::max(p.last, q.last);
                if (projection(range(first, last + 1))) {
                    ++m_work.bvhMonotonePathPrunes;
                    continue;
                }
            }
            if (p.count == 1 && q.count == 1) {
                ++m_work.bvhLeafCandidates;
                if (!canGenerate(1) || !reserveAdditional(pairs, 1) || !generate(1)) { return false; }
                if (!compare()) { return false; }
                const bool precedes = p.leaf < q.leaf;
                pairs.emplace_back(precedes ? p.leaf : q.leaf, precedes ? q.leaf : p.leaf);
            } else if (q.count == 1 || (p.count > 1 && p.count >= q.count)) {
                ++m_work.bvhExpandedPairs;
                if (!push(p.right, b) || !push(p.left, b)) {
                    return false;
                }
            } else if (!push(a, q.right) || !push(a, q.left)) {
                ++m_work.bvhExpandedPairs;
                return false;
            } else {
                ++m_work.bvhExpandedPairs;
            }
        }
        return heapSort(pairs, 0, pairs.size(), [](const auto& a, const auto& b) { return a < b; });
    }

    bool pathProjection(const LC_IntersectionDomain& box, const std::size_t first, const std::size_t last,
                        bool& proved) {
        const auto& m_segments = *m_sourceSegments;
        proved = false;
        if (m_segments[box.segmentA].branch != m_segments[box.segmentB].branch) {
            return true;
        }
        Bounds start;
        Bounds end;
        // Include the tails and every intervening leaf, not just the two refined cells.
        if (!bound(box.segmentA, LC_Interval::hull(box.parameterA.lo(), m_leaves[first].parameter.hi()), start) ||
            !bound(box.segmentB, LC_Interval::hull(m_leaves[last].parameter.lo(), box.parameterB.hi()), end)) {
            return false;
        }
        Bounds all = united(start, end);
        if (first + 1 < last) {
            all = united(all, range(first + 1, last));
        }
        proved = projection(all);
        return true;
    }
    bool validDomain(const LC_IntersectionDomain& box) const {
        const auto& m_segments = *m_sourceSegments;
        return box.segmentA < m_segments.size() && box.segmentB < m_segments.size() &&
            includes(LC_Interval::hull(m_segments[box.segmentA].t0, m_segments[box.segmentA].t1), box.parameterA) &&
            includes(LC_Interval::hull(m_segments[box.segmentB].t0, m_segments[box.segmentB].t1), box.parameterB);
    }
    static bool covers(const LC_IntersectionDomain& outer, const LC_IntersectionDomain& inner) {
        return outer.segmentA == inner.segmentA && outer.segmentB == inner.segmentB &&
            includes(outer.parameterA, inner.parameterA) && includes(outer.parameterB, inner.parameterB);
    }
    bool analytic(const LC_IntersectionDomain& box, LC_AnalyticIntersectionCertificate& certificate) {
        if (!this->certificate()) { return false; }
        certificate = m_curves.certifyIntersection(box);
        using Outcome = LC_AnalyticIntersectionCertificate::Outcome;
        if (certificate.outcome == Outcome::Unavailable) {
            return true;
        }
        if (!validDomain(certificate.proofDomain) || !covers(certificate.proofDomain, box)) {
            return fail(LC_IntersectionStatus::InvalidInput);
        }
        if (certificate.outcome == Outcome::Excluded) {
            if (certificate.proof != LC_IntersectionProof::AnalyticExclusion) {
                return fail(m_retained ? LC_IntersectionStatus::InvalidInput : LC_IntersectionStatus::AmbiguousTopology);
            }
        } else if (certificate.outcome == Outcome::Unique) {
            if (certificate.proof != LC_IntersectionProof::AnalyticEndpoint &&
                certificate.proof != LC_IntersectionProof::AnalyticCusp &&
                certificate.proof != LC_IntersectionProof::AnalyticTangency &&
                certificate.proof != LC_IntersectionProof::AnalyticMonotoneTransverse) {
                return fail(m_retained ? LC_IntersectionStatus::InvalidInput : LC_IntersectionStatus::AmbiguousTopology);
            }
            if (!includes(certificate.proofDomain.parameterA, certificate.isolationA) ||
                !includes(certificate.proofDomain.parameterB, certificate.isolationB)) {
                return fail(LC_IntersectionStatus::InvalidInput);
            }
            using Kind = LC_ParametricIntersection::Kind;
            if (certificate.kind != Kind::Transverse && certificate.kind != Kind::Tangent && certificate.kind != Kind::Endpoint) {
                return fail(LC_IntersectionStatus::InvalidInput);
            }
        } else {
            return fail(LC_IntersectionStatus::InvalidInput);
        }
        return true;
    }
    bool krawczyk(const LC_IntersectionDomain& requested, const bool inflate, Inclusion& result) {
        const auto& m_segments = *m_sourceSegments;
        result = {};
        result.proofDomain = requested;
        if (inflate) {
            const auto enlarged = [padding = m_options.strictProofDomainPadding](const LC_Interval& input,
                                                                               const LC_ParametricSegment& segment) {
                const double margin = padding * input.hi() - padding * input.lo();
                return LC_Interval::hull(std::max(segment.t0, input.lo() - margin),
                                         std::min(segment.t1, input.hi() + margin));
            };
            result.proofDomain.parameterA = enlarged(requested.parameterA, m_segments[requested.segmentA]);
            result.proofDomain.parameterB = enlarged(requested.parameterB, m_segments[requested.segmentB]);
        }
        const auto& box = result.proofDomain;
        // Keep the inverse Jacobian and interval residual in local coordinates
        // so large absolute parameter values do not dominate contraction rounding.
        const auto normalize = [](const LC_Interval& parameter, double& origin, double& scale,
                                  LC_Interval& normalized) {
            origin = centre(parameter);
            scale = std::max(origin - parameter.lo(), parameter.hi() - origin);
            if (!(scale > 0.0) || !std::isfinite(scale)) {
                if (parameter.lo() == parameter.hi()) {
                    scale = 1.0;
                } else {
                    return false;
                }
            }
            normalized = (parameter - LC_Interval::point(origin)) / LC_Interval::point(scale);
            return finite(normalized);
        };
        double originA = 0.0;
        double originB = 0.0;
        double scaleA = 0.0;
        double scaleB = 0.0;
        LC_Interval normalizedA;
        LC_Interval normalizedB;
        if (!normalize(box.parameterA, originA, scaleA, normalizedA) ||
            !normalize(box.parameterB, originB, scaleB, normalizedB)) {
            return true;
        }
        Bounds a;
        Bounds b;
        Bounds pointA;
        Bounds pointB;
        const double t = originA;
        const double u = originB;
        if (!bound(box.segmentA, box.parameterA, a) || !bound(box.segmentB, box.parameterB, b) ||
            !bound(box.segmentA, LC_Interval::point(t), pointA) ||
            !bound(box.segmentB, LC_Interval::point(u), pointB)) {
            return false;
        }
        RS_Vector pa;
        RS_Vector da;
        RS_Vector pb;
        RS_Vector db;
        if (!m_curves.evaluate(box.segmentA, t, pa, da) || !m_curves.evaluate(box.segmentB, u, pb, db) ||
            !isFinite(pa) || !isFinite(pb) || !isFinite(da) || !isFinite(db) ||
            pa.z != 0.0 || pb.z != 0.0 || da.z != 0.0 || db.z != 0.0) {
            return fail(LC_IntersectionStatus::InvalidInput);
        }
        const double dax = da.x * scaleA;
        const double day = da.y * scaleA;
        const double dbx = db.x * scaleB;
        const double dby = db.y * scaleB;
        const double sa = std::max(std::abs(dax), std::abs(day));
        const double sb = std::max(std::abs(dbx), std::abs(dby));
        if (!(sa > 0.0) || !(sb > 0.0)) {
            return true;
        }
        const double ax = dax / sa;
        const double ay = day / sa;
        const double bx = dbx / sb;
        const double by = dby / sb;
        const double det = -ax * by + bx * ay;
        if (det == 0.0 || !std::isfinite(det)) {
            return true;
        }
        const double r00 = (-by / det) / sa;
        const double r01 = (bx / det) / sa;
        const double r10 = (-ay / det) / sb;
        const double r11 = (ax / det) / sb;
        if (!std::isfinite(r00) || !std::isfinite(r01) || !std::isfinite(r10) || !std::isfinite(r11)) {
            return true;
        }
        const auto pt = [](const double value) { return LC_Interval::point(value); };
        const LC_Interval fx = pointA.x - pointB.x;
        const LC_Interval fy = pointA.y - pointB.y;
        const LC_Interval jax = a.dx * pt(scaleA);
        const LC_Interval jay = a.dy * pt(scaleA);
        const LC_Interval jbx = b.dx * pt(scaleB);
        const LC_Interval jby = b.dy * pt(scaleB);
        const LC_Interval m00 = pt(1.0) - (pt(r00) * jax + pt(r01) * jay);
        const LC_Interval m01 = pt(r00) * jbx + pt(r01) * jby;
        const LC_Interval m10 = -(pt(r10) * jax + pt(r11) * jay);
        const LC_Interval m11 = pt(1.0) + pt(r10) * jbx + pt(r11) * jby;
        const LC_Interval dt = normalizedA;
        const LC_Interval du = normalizedB;
        const LC_Interval kt = -(pt(r00) * fx + pt(r01) * fy) + m00 * dt + m01 * du;
        const LC_Interval ku = -(pt(r10) * fx + pt(r11) * fy) + m10 * dt + m11 * du;
        if (!finite(kt) || !finite(ku)) {
            return true;
        }
        result.a = intersect(pt(originA) + pt(scaleA) * kt, box.parameterA);
        result.b = intersect(pt(originB) + pt(scaleB) * ku, box.parameterB);
        if (!result.a.isValid() || !result.b.isValid()) {
            result.kind = Inclusion::Kind::Excluded;
        } else if (kt.lo() > normalizedA.lo() && kt.hi() < normalizedA.hi() &&
                   ku.lo() > normalizedB.lo() && ku.hi() < normalizedB.hi()) {
            // Full-dimensional strict inclusion proves uniqueness and regularity:
            // Rump, Acta Numerica 2010, Theorem 13.3. R consists of exact finite doubles.
            result.kind = Inclusion::Kind::Unique;
        }
        return true;
    }
    bool makeEvent(const LC_IntersectionDomain& proof, const LC_Interval& a, const LC_Interval& b,
                   const LC_IntersectionProof category, LC_ParametricIntersection& out,
                   const LC_ParametricIntersection::Kind kind = LC_ParametricIntersection::Kind::Transverse,
                   LC_Interval* imageX = nullptr, LC_Interval* imageY = nullptr) {
        const auto& m_segments = *m_sourceSegments;
        if (proof.segmentA == proof.segmentB && overlaps(a, b)) {
            return fail(m_retained ? LC_IntersectionStatus::InvalidInput : LC_IntersectionStatus::AmbiguousTopology);
        }
        Bounds pa;
        Bounds pb;
        if (!bound(proof.segmentA, a, pa) || !bound(proof.segmentB, b, pb)) {
            return false;
        }
        const LC_Interval x = intersect(pa.x, pb.x);
        const LC_Interval y = intersect(pa.y, pb.y);
        if (!finite(x) || !finite(y)) {
            return fail(LC_IntersectionStatus::InvalidInput);
        }
        if (!generate(1)) {
            return false;
        }
        if (imageX) { *imageX = x; }
        if (imageY) { *imageY = y; }
        out = {};
        out.branchA = m_segments[proof.segmentA].branch;
        out.branchB = m_segments[proof.segmentB].branch;
        out.parameterA = centre(a);
        out.parameterB = centre(b);
        out.point = RS_Vector{centre(x), centre(y)};
        out.proof = category;
        out.kind = kind;
        out.isolation = domain(proof.segmentA, a, proof.segmentB, b);
        out.proofDomain = proof;
        if (!compare()) { return false; }
        if (std::make_pair(out.branchB, out.parameterB) < std::make_pair(out.branchA, out.parameterA)) {
            std::swap(out.branchA, out.branchB);
            std::swap(out.parameterA, out.parameterB);
            std::swap(out.isolation.segmentA, out.isolation.segmentB);
            std::swap(out.isolation.parameterA, out.isolation.parameterB);
            std::swap(out.proofDomain.segmentA, out.proofDomain.segmentB);
            std::swap(out.proofDomain.parameterA, out.proofDomain.parameterB);
        }
        return true;
    }
    bool solve(const LC_IntersectionDomain& initial, const std::size_t first, const std::size_t last) {
        std::vector<Cell> pending;
        if (!canConsume() || !canGenerate(1) || !reserveAdditional(pending, 1) || !generate(1)) { return false; }
        pending.push_back({initial, 0});
        while (!pending.empty()) {
            if (!consume(m_work.refinementBoxPairs)) {
                return false;
            }
            const Cell cell = pending.back();
            pending.pop_back();
            m_work.deepestPairRefinement = std::max(m_work.deepestPairRefinement, cell.depth);
            Bounds a;
            Bounds b;
            if (!bound(cell.box.segmentA, cell.box.parameterA, a) ||
                !bound(cell.box.segmentB, cell.box.parameterB, b)) {
                return false;
            }
            if (disjoint(a, b)) {
                continue;
            }
            bool injectivePath = false;
            if (!pathProjection(cell.box, first, last, injectivePath)) {
                return false;
            }
            if (injectivePath) {
                continue;
            }
            LC_AnalyticIntersectionCertificate certificate;
            if (!analytic(cell.box, certificate)) {
                return false;
            }
            using Outcome = LC_AnalyticIntersectionCertificate::Outcome;
            if (certificate.outcome == Outcome::Excluded) {
                continue;
            }
            LC_ParametricIntersection event;
            LC_Interval imageX;
            LC_Interval imageY;
            if (certificate.outcome == Outcome::Unique) {
                if (!reserveEvent() || !makeEvent(certificate.proofDomain, certificate.isolationA, certificate.isolationB,
                               certificate.proof, event, certificate.kind,
                               m_retained ? &imageX : nullptr, m_retained ? &imageY : nullptr) ||
                    !appendEvent(event, imageX, imageY)) {
                    return false;
                }
                continue;
            }
            Inclusion inclusion;
            if (!krawczyk(cell.box, true, inclusion)) {
                return false;
            }
            if (inclusion.kind == Inclusion::Kind::Excluded) {
                continue;
            }
            if (inclusion.kind == Inclusion::Kind::Unique) {
                if (!overlaps(inclusion.a, cell.box.parameterA) || !overlaps(inclusion.b, cell.box.parameterB)) {
                    continue; // the sole root of the inflated proof domain is outside this original cell
                }
                if (!reserveEvent() || !makeEvent(inclusion.proofDomain, inclusion.a, inclusion.b,
                               LC_IntersectionProof::IntervalUniqueTransverse, event,
                               LC_ParametricIntersection::Kind::Transverse,
                               m_retained ? &imageX : nullptr, m_retained ? &imageY : nullptr) ||
                    !appendEvent(event, imageX, imageY)) {
                    return false;
                }
                continue;
            }
            if (cell.depth >= m_options.maxDepth) {
                m_hasFailureDomain = true;
                m_failureDomain = cell.box;
                m_failureDepth = cell.depth;
                return fail(LC_IntersectionStatus::LimitExceeded);
            }
            const bool first = std::hypot(a.x.width(), a.y.width()) >= std::hypot(b.x.width(), b.y.width());
            const LC_Interval parameter = first ? cell.box.parameterA : cell.box.parameterB;
            const double middle = centre(parameter);
            if (!(parameter.lo() < middle && middle < parameter.hi())) {
                m_hasFailureDomain = true;
                m_failureDomain = cell.box;
                m_failureDepth = cell.depth;
                return fail(LC_IntersectionStatus::AmbiguousTopology);
            }
            if (!canGenerate(2) || !reserveAdditional(pending, 2) || !generate(2)) {
                return fail(LC_IntersectionStatus::LimitExceeded);
            }
            Cell left{cell.box, cell.depth + 1};
            Cell right{cell.box, cell.depth + 1};
            (first ? left.box.parameterA : left.box.parameterB) = LC_Interval::hull(parameter.lo(), middle);
            (first ? right.box.parameterA : right.box.parameterB) = LC_Interval::hull(middle, parameter.hi());
            pending.push_back(right);
            pending.push_back(left);
        }
        return true;
    }

    bool shrink(const std::size_t index, bool& changed, const unsigned depth, const bool ordering = true) {
        changed = false;
        if (m_retained && m_roots[index].snapshot.admittedContractions >= m_rootDepthLimit) {
            return fail(LC_IntersectionStatus::LimitExceeded);
        }
        if (!consume(m_work.certificateBoxPairs)) {
            return false;
        }
        if (ordering) {
            m_work.deepestOrderingRefinement = std::max(m_work.deepestOrderingRefinement, depth);
        }
        if (m_retained) {
            const unsigned admitted = ++m_roots[index].snapshot.admittedContractions;
            m_work.deepestRootRefinement = std::max(m_work.deepestRootRefinement, admitted);
            if (m_callWork) {
                m_callWork->deepestRootRefinement = std::max(m_callWork->deepestRootRefinement, admitted);
            }
        }
        auto& event = eventAt(index);
        Inclusion inclusion;
        if (!krawczyk(event.isolation, false, inclusion)) {
            return false;
        }
        if (inclusion.kind == Inclusion::Kind::Excluded) {
            return fail(LC_IntersectionStatus::InvalidInput); // contradicts the existing existence proof
        }
        LC_Interval a = inclusion.a;
        LC_Interval b = inclusion.b;
        if (!finite(a) || !finite(b)) {
            LC_AnalyticIntersectionCertificate certificate;
            if (!analytic(event.isolation, certificate)) {
                return false;
            }
            using Outcome = LC_AnalyticIntersectionCertificate::Outcome;
            if (certificate.outcome == Outcome::Excluded) {
                return fail(LC_IntersectionStatus::InvalidInput);
            }
            if (certificate.outcome == Outcome::Unavailable) {
                return true;
            }
            a = intersect(event.isolation.parameterA, certificate.isolationA);
            b = intersect(event.isolation.parameterB, certificate.isolationB);
            if (!finite(a) || !finite(b)) {
                return fail(LC_IntersectionStatus::InvalidInput);
            }
        }
        if (a.lo() == event.isolation.parameterA.lo() && a.hi() == event.isolation.parameterA.hi() &&
            b.lo() == event.isolation.parameterB.lo() && b.hi() == event.isolation.parameterB.hi()) {
            return true;
        }
        LC_ParametricIntersection narrowed;
        LC_Interval imageX;
        LC_Interval imageY;
        const auto& provenance = m_retained && m_issued ? m_roots[index].issuedEvent : event;
        if (!makeEvent(provenance.proofDomain, a, b, provenance.proof, narrowed, provenance.kind,
                       m_retained ? &imageX : nullptr, m_retained ? &imageY : nullptr)) {
            return false;
        }
        if (m_retained) {
            auto& root = m_roots[index];
            imageX = intersect(imageX, root.snapshot.imageX);
            imageY = intersect(imageY, root.snapshot.imageY);
            if (!finite(imageX) || !finite(imageY) ||
                (m_issued && !covers(root.issuedEvent.isolation, narrowed.isolation))) {
                return fail(LC_IntersectionStatus::InvalidInput);
            }
            narrowed.point = RS_Vector{centre(imageX), centre(imageY)};
            root.snapshot.imageX = imageX;
            root.snapshot.imageY = imageY;
        }
        event = narrowed;
        changed = true;
        return true;
    }

    /** Compare every shared occurrence, not just events with the same partner branch. */
    bool orderedOccurrences(const LC_ParametricIntersection& a, const LC_ParametricIntersection& b) {
        const auto& m_segments = *m_sourceSegments;
        const std::pair<std::size_t, LC_Interval> aa[] = {
            {a.branchA, a.isolation.parameterA}, {a.branchB, a.isolation.parameterB}};
        const std::pair<std::size_t, LC_Interval> bb[] = {
            {b.branchA, b.isolation.parameterA}, {b.branchB, b.isolation.parameterB}};
        for (std::size_t i = 0; i < 2; ++i) {
            const auto& x = aa[i];
            for (std::size_t j = 0; j < 2; ++j) {
                const auto& y = bb[j];
                if (x.first == y.first && overlaps(x.second, y.second) && !samePoint(x.second, y.second)) {
                    if (!m_options.analyticOccurrenceIdentity) { return false; }
                    if (!certificate()) { return false; }
                    const auto certificate = m_curves.certifyOccurrenceIdentity(a, i == 0, b, j == 0);
                    if (!certificate.available) { return false; }
                    const auto validDomain = [&](const LC_IntersectionDomain& domain,
                                                 const LC_ParametricIntersection& event) {
                        if (domain.segmentA != event.isolation.segmentA ||
                            domain.segmentB != event.isolation.segmentB ||
                            domain.segmentA >= m_segments.size() || domain.segmentB >= m_segments.size() ||
                            !finite(domain.parameterA) || !finite(domain.parameterB)) { return false; }
                        const auto& sa = m_segments[domain.segmentA];
                        const auto& sb = m_segments[domain.segmentB];
                        return sa.t0 <= domain.parameterA.lo() && domain.parameterA.hi() <= sa.t1 &&
                            sb.t0 <= domain.parameterB.lo() && domain.parameterB.hi() <= sb.t1 &&
                            covers(domain, event.isolation);
                    };
                    const auto& ca = i == 0 ? certificate.firstDomain.parameterA : certificate.firstDomain.parameterB;
                    const auto& cb = j == 0 ? certificate.secondDomain.parameterA : certificate.secondDomain.parameterB;
                    if (!validDomain(certificate.firstDomain, a) || !validDomain(certificate.secondDomain, b) ||
                        !finite(certificate.parameter) || certificate.parameter.lo() < ca.lo() ||
                        certificate.parameter.hi() > ca.hi() || certificate.parameter.lo() < cb.lo() ||
                        certificate.parameter.hi() > cb.hi() || !overlaps(certificate.parameter, x.second) ||
                        !overlaps(certificate.parameter, y.second)) {
                        return fail(m_retained ? LC_IntersectionStatus::InvalidInput : LC_IntersectionStatus::AmbiguousTopology);
                    }
                }
            }
        }
        return true;
    }

    bool merge(const std::size_t first, const std::size_t second, bool& merged) {
        merged = false;
        auto& a = eventAt(first);
        const auto& b = eventAt(second);
        if (a.branchA != b.branchA || a.branchB != b.branchB ||
            !overlaps(a.isolation.parameterA, b.isolation.parameterA) ||
            !overlaps(a.isolation.parameterB, b.isolation.parameterB)) {
            return true;
        }
        LC_IntersectionDomain proof;
        LC_IntersectionProof category;
        LC_ParametricIntersection::Kind kind;
        if (covers(a.proofDomain, b.isolation) ||
            (samePoint(a.isolation.parameterA, b.isolation.parameterA) &&
             samePoint(a.isolation.parameterB, b.isolation.parameterB))) {
            proof = a.proofDomain;
            category = a.proof;
            kind = a.kind;
        } else if (covers(b.proofDomain, a.isolation)) {
            proof = b.proofDomain;
            category = b.proof;
            kind = b.kind;
        } else if (a.isolation.segmentA == b.isolation.segmentA && a.isolation.segmentB == b.isolation.segmentB) {
            const LC_IntersectionDomain common = domain(a.isolation.segmentA,
                LC_Interval::hull(a.isolation.parameterA, b.isolation.parameterA), a.isolation.segmentB,
                LC_Interval::hull(a.isolation.parameterB, b.isolation.parameterB));
            LC_AnalyticIntersectionCertificate certificate;
            if (!analytic(common, certificate)) {
                return false;
            }
            using Outcome = LC_AnalyticIntersectionCertificate::Outcome;
            if (certificate.outcome == Outcome::Excluded) {
                return fail(LC_IntersectionStatus::InvalidInput);
            }
            if (certificate.outcome == Outcome::Unique) {
                proof = certificate.proofDomain;
                category = certificate.proof;
                kind = certificate.kind;
            } else {
                Inclusion inclusion;
                if (!krawczyk(common, true, inclusion)) {
                    return false;
                }
                if (inclusion.kind == Inclusion::Kind::Excluded) {
                    return fail(LC_IntersectionStatus::InvalidInput);
                }
                if (inclusion.kind != Inclusion::Kind::Unique) {
                    return true;
                }
                proof = inclusion.proofDomain;
                category = LC_IntersectionProof::IntervalUniqueTransverse;
                kind = LC_ParametricIntersection::Kind::Transverse;
            }
        } else {
            return true;
        }
        const LC_Interval ta = intersect(a.isolation.parameterA, b.isolation.parameterA);
        const LC_Interval tb = intersect(a.isolation.parameterB, b.isolation.parameterB);
        LC_ParametricIntersection combined;
        LC_Interval imageX;
        LC_Interval imageY;
        if (!makeEvent(proof, ta, tb, category, combined, kind,
                       m_retained ? &imageX : nullptr, m_retained ? &imageY : nullptr)) {
            return false;
        }
        if (m_retained) {
            auto& into = m_roots[first].snapshot;
            const auto& from = m_roots[second].snapshot;
            imageX = intersect(intersect(imageX, into.imageX), from.imageX);
            imageY = intersect(intersect(imageY, into.imageY), from.imageY);
            if (!finite(imageX) || !finite(imageY)) {
                return fail(LC_IntersectionStatus::InvalidInput);
            }
            combined.point = RS_Vector{centre(imageX), centre(imageY)};
            into.imageX = imageX;
            into.imageY = imageY;
            into.admittedContractions = std::max(into.admittedContractions, from.admittedContractions);
        }
        a = combined;
        merged = true;
        return true;
    }

    bool order() {
        std::vector<bool> removed;
        if (eventCount() > removed.max_size() || !canGenerate(eventCount())) {
            return fail(LC_IntersectionStatus::LimitExceeded);
        }
        removed.reserve(eventCount());
        if (!generate(eventCount())) { return false; }
        removed.resize(eventCount(), false);
        for (std::size_t i = 0; i < eventCount(); ++i) {
            if (removed[i]) {
                continue;
            }
            for (std::size_t j = i + 1; j < eventCount(); ++j) {
                if (removed[j]) {
                    continue;
                }
                for (unsigned attempt = 0;; ++attempt) {
                    if (!consume(m_work.certificateBoxPairs)) {
                        return false;
                    }
                    m_work.deepestOrderingRefinement = std::max(m_work.deepestOrderingRefinement, attempt);
                    bool merged = false;
                    if (!merge(i, j, merged)) {
                        return false;
                    }
                    if (merged) {
                        removed[j] = true;
                        break;
                    }
                    if (orderedOccurrences(eventAt(i), eventAt(j))) {
                        break;
                    }
                    if (!good()) { return false; }
                    if (attempt >= m_options.maxDepth) {
                        return fail(LC_IntersectionStatus::LimitExceeded);
                    }
                    bool changedA = false;
                    bool changedB = false;
                    if (!shrink(i, changedA, attempt + 1) || !shrink(j, changedB, attempt + 1)) {
                        return false;
                    }
                    if (!changedA && !changedB) {
                        return fail(LC_IntersectionStatus::AmbiguousTopology);
                    }
                }
            }
        }
        std::size_t count = 0;
        for (std::size_t i = 0; i < eventCount(); ++i) {
            if (!removed[i]) {
                if (m_retained) { m_roots[count++] = m_roots[i]; }
                else { m_events[count++] = m_events[i]; }
            }
        }
        const auto precedes = [](const LC_ParametricIntersection& a, const LC_ParametricIntersection& b) {
            return std::make_tuple(a.branchA, a.isolation.parameterA.lo(), a.branchB, a.isolation.parameterB.lo(),
                                   a.isolation.segmentA, a.isolation.segmentB) <
                   std::make_tuple(b.branchA, b.isolation.parameterA.lo(), b.branchB, b.isolation.parameterB.lo(),
                                   b.isolation.segmentA, b.isolation.segmentB);
        };
        if (m_retained) {
            m_roots.resize(count);
            return heapSort(m_roots, 0, count, [&](const Root& a, const Root& b) {
                return precedes(a.snapshot.event, b.snapshot.event);
            });
        } else {
            m_events.resize(count);
            return heapSort(m_events, 0, count, precedes);
        }
    }

    const LC_ParametricCurves& m_curves;
    const LC_IntersectionOptions& m_options;
    const std::vector<LC_ParametricSegment>* m_sourceSegments{nullptr};
    std::size_t m_remainingSeeds{0};
    bool m_retained{false};
    bool m_issued{false};
    LC_IntersectionStatus m_status{LC_IntersectionStatus::Ok};
    LC_IntersectionWorkStats m_work;
    bool m_hasFailureDomain{false};
    LC_IntersectionDomain m_failureDomain{};
    unsigned m_failureDepth{0};
    std::vector<Piece> m_leaves;
    std::vector<Bounds> m_parameterBounds;
    std::vector<LC_ParametricIntersection> m_events;
    std::vector<Root> m_roots;
    LC_IntersectionWorkStats* m_callWork{nullptr};
    std::size_t m_callPairLimit{0};
    std::size_t m_callItemLimit{0};
    std::size_t m_callOrderingLimit{0};
    unsigned m_rootDepthLimit{0};
};

} // namespace

namespace LC_CurveIntersectionDetail {

LC_IntersectionResult findStrictIntersections(const LC_ParametricCurves& curves, const LC_IntersectionOptions& options) {
    return StrictSolver{curves, options}.run();
}

} // namespace LC_CurveIntersectionDetail

struct LC_CertifiedIntersectionSession::Impl {
    Impl(std::unique_ptr<const LC_ParametricCurves> provider, const LC_IntersectionOptions& settings,
         const LC_IntersectionWorkStats& initialWork)
        : curves{std::move(provider)}, options{settings}, issuer{std::make_shared<const unsigned char>(0)},
          solver{*curves, options, true, initialWork} {}

    bool matches(const std::weak_ptr<const void>& token, const std::size_t index) const {
        return !token.expired() && !token.owner_before(issuer) && !issuer.owner_before(token) &&
               index < solver.rootCount();
    }

    // These owners precede the proof core, whose references remain stable even when the public session moves.
    std::unique_ptr<const LC_ParametricCurves> curves;
    LC_IntersectionOptions options;
    std::shared_ptr<const void> issuer;
    StrictSolver solver;
};

LC_CertifiedIntersectionSession::LC_CertifiedIntersectionSession(std::unique_ptr<Impl> impl)
    : m_impl{std::move(impl)} {}
LC_CertifiedIntersectionSession::~LC_CertifiedIntersectionSession() = default;
LC_CertifiedIntersectionSession::LC_CertifiedIntersectionSession(LC_CertifiedIntersectionSession&&) noexcept = default;
LC_CertifiedIntersectionSession& LC_CertifiedIntersectionSession::operator=(LC_CertifiedIntersectionSession&&) noexcept = default;

std::size_t LC_CertifiedIntersectionSession::rootCount() const {
    return m_impl ? m_impl->solver.rootCount() : 0;
}

bool LC_CertifiedIntersectionSession::hasValidProofs() const noexcept {
    return m_impl && m_impl->solver.hasValidProofs();
}

LC_CertifiedRootHandle LC_CertifiedIntersectionSession::rootHandle(const std::size_t index) const {
    LC_CertifiedRootHandle handle;
    if (index < rootCount()) {
        handle.m_issuer = m_impl->issuer;
        handle.m_index = index;
    }
    return handle;
}

std::optional<LC_CertifiedRootSnapshot> LC_CertifiedIntersectionSession::snapshot(const LC_CertifiedRootHandle& handle) const {
    if (!m_impl || !m_impl->matches(handle.m_issuer, handle.m_index)) {
        return std::nullopt;
    }
    return m_impl->solver.snapshot(handle.m_index);
}

LC_CertifiedContractionResult LC_CertifiedIntersectionSession::contract(
    const LC_CertifiedRootHandle& handle, const LC_CertifiedContractionAllowance& allowance,
    LC_IntersectionWorkStats* workOnExit) {
    if (workOnExit) { *workOnExit = {}; }
    if (!m_impl || !m_impl->matches(handle.m_issuer, handle.m_index)) {
        return {};
    }
    return m_impl->solver.contract(handle.m_index, allowance, workOnExit);
}

const LC_IntersectionWorkStats& LC_CertifiedIntersectionSession::cumulativeWork() const {
    static const LC_IntersectionWorkStats empty;
    return m_impl ? m_impl->solver.work() : empty;
}

LC_CertifiedQueryResult findCertifiedIntersections(
    std::unique_ptr<const LC_ParametricCurves> curves, LC_IntersectionOptions options,
    LC_IntersectionWorkStats* workOnExit) {
    LC_CertifiedQueryResult result;
    if (workOnExit) { *workOnExit = {}; }
    struct ReportWork {
        const LC_IntersectionWorkStats& work;
        LC_IntersectionWorkStats* output;
        ~ReportWork() { if (output) { *output = work; } }
    } report{result.work, workOnExit};
    if (!curves || !(options.tolerance > 0.0) || !std::isfinite(options.tolerance) || options.maxGeneratedItems == 0 ||
        !std::isfinite(options.strictProofDomainPadding) || options.strictProofDomainPadding < 0 ||
        options.strictProofDomainPadding > 0.25) {
        return result;
    }
    // Two fixed metadata tokens cover the owned session/PIMPL and issuer control block before allocation.
    if (options.maxGeneratedItems < 2) {
        result.status = LC_IntersectionStatus::LimitExceeded;
        return result;
    }
    options.strict = true;
    result.work.generatedItems = 2;
    auto impl = std::make_unique<LC_CertifiedIntersectionSession::Impl>(std::move(curves), options, result.work);
    const auto queried = impl->solver.run(&result.work);
    result.status = queried.status;
    result.work = queried.work;
    result.hasFailureDomain = queried.hasFailureDomain;
    result.failureDomain = queried.failureDomain;
    result.failureDepth = queried.failureDepth;
    if (queried.status == LC_IntersectionStatus::Ok) {
        result.session.reset(new LC_CertifiedIntersectionSession{std::move(impl)});
    }
    return result;
}
