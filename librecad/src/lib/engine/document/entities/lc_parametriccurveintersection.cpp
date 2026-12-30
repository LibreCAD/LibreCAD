/*******************************************************************************
 *
 This file is part of the LibreCAD project, a 2D CAD program

 Copyright (C) 2026 LibreCAD.org

 This program is free software; you can redistribute it and/or
 modify it under the terms of the GNU General Public License
 as published by the Free Software Foundation; either version 2
 of the License, or (at your option) any later version.

 This program is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with this program; if not, write to the Free Software
 Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 ******************************************************************************/

#include "lc_parametriccurveintersection.h"
#include "lc_curveintersectiondetail.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <tuple>
#include <utility>

using namespace LC_CurveIntersectionDetail;

namespace {

constexpr double g_eps = std::numeric_limits<double>::epsilon();

double mid(const LC_Interval& v) {
    return 0.5 * (v.lo() + v.hi());
}

/** The largest distance from @p p to a point of the box. */
double farthest(const LC_Interval& x, const LC_Interval& y, const RS_Vector& p) {
    const double dx = std::max(std::abs(x.lo() - p.x), std::abs(x.hi() - p.x));
    const double dy = std::max(std::abs(y.lo() - p.y), std::abs(y.hi() - p.y));
    return std::hypot(dx, dy);
}

/** The gap between two boxes; zero when they overlap. */
double gap(const LC_Interval& ax, const LC_Interval& ay, const LC_Interval& bx, const LC_Interval& by) {
    const double gx = std::max({0.0, ax.lo() - bx.hi(), bx.lo() - ax.hi()});
    const double gy = std::max({0.0, ay.lo() - by.hi(), by.lo() - ay.hi()});
    return std::hypot(gx, gy);
}

bool isMonotone(const LC_Interval& dx, const LC_Interval& dy) {
    return hasStrictProjection(dx, dy);
}

/**
 * The directions a derivative box holds, as angles from @p reference in
 * [lo, hi]; false when the box holds zero, and so every direction.
 */
bool directions(const LC_Interval& dx, const LC_Interval& dy, const double reference, double& lo, double& hi) {
    if (!dx.isValid() || !dy.isValid() || !std::isfinite(dx.width()) || !std::isfinite(dy.width()) ||
        (dx.containsZero() && dy.containsZero())) {
        return false;
    }
    const double centre = std::atan2(mid(dy), mid(dx));
    lo = 0.0;
    hi = 0.0;
    for (const double x : {dx.lo(), dx.hi()}) {
        for (const double y : {dy.lo(), dy.hi()}) {
            const double delta = std::remainder(std::atan2(y, x) - centre, 2.0 * M_PI);
            lo = std::min(lo, delta);
            hi = std::max(hi, delta);
        }
    }
    const double shift = std::remainder(centre - reference, 2.0 * M_PI);
    lo += shift;
    hi += shift;
    return true;
}

/**
 * Two derivative boxes whose directions together lie in an open half plane:
 * pieces with such tangents that share an end are monotone along the middle
 * direction together, and meet nowhere else.
 */
bool jointlyMonotone(const LC_Interval& dx1, const LC_Interval& dy1, const LC_Interval& dx2, const LC_Interval& dy2) {
    const double reference = std::atan2(mid(dy1), mid(dx1));
    double lo1 = 0.0;
    double hi1 = 0.0;
    double lo2 = 0.0;
    double hi2 = 0.0;
    return directions(dx1, dy1, reference, lo1, hi1) && directions(dx2, dy2, reference, lo2, hi2) &&
           std::max(hi1, hi2) - std::min(lo1, lo2) < M_PI;
}

struct Leaf {
    std::size_t segment;
    std::size_t branch;
    /** Position among the leaves of its branch. */
    std::size_t order;
    double a;
    double b;
    bool monotone;
    bool cornerNext;
    LC_Interval x;
    LC_Interval y;
    LC_Interval dx;
    LC_Interval dy;
};

/** Prove separation by enclosing the curve difference along a midpoint normal. */
bool separatedByTangentNormal(const Bounds& a, const Bounds& b, const RS_Vector& pa, const RS_Vector& pb, const RS_Vector& da,
                              const RS_Vector& db, const LC_Interval& ta, const LC_Interval& tb) {
    const double lengthA = std::hypot(da.x, da.y);
    const double lengthB = std::hypot(db.x, db.y);
    const RS_Vector& tangent = (lengthA >= lengthB) ? da : db;
    const double length = std::max(lengthA, lengthB);
    if (!(length > 0.0) || !std::isfinite(length)) {
        return false;
    }
    const double nx = -tangent.y / length;
    const double ny = tangent.x / length;
    const double centreA = mid(ta);
    const double centreB = mid(tb);
    const double value = nx * (pa.x - pb.x) + ny * (pa.y - pb.y);
    const double margin = 64.0 * g_eps * (std::abs(pa.x) + std::abs(pa.y) + std::abs(pb.x) + std::abs(pb.y));
    const LC_Interval midpoint = LC_Interval::hull(value - margin, value + margin);
    const LC_Interval derivativeA = LC_Interval::point(nx) * a.dx + LC_Interval::point(ny) * a.dy;
    const LC_Interval derivativeB = LC_Interval::point(nx) * b.dx + LC_Interval::point(ny) * b.dy;
    const LC_Interval difference =
        midpoint + derivativeA * (ta - LC_Interval::point(centreA)) - derivativeB * (tb - LC_Interval::point(centreB));
    return difference.excludesZero();
}

class Solver {
public:
    Solver(const LC_ParametricCurves& curves, const LC_IntersectionOptions& options)
        : m_curves{curves},
          m_options{options},
          m_segments{curves.segments()} {
    }

    LC_IntersectionResult run() {
        LC_IntersectionResult result;
        if (!(m_options.tolerance > 0.0) || !std::isfinite(m_options.tolerance) || !validSegments()) {
            return result;
        }
        result.status = buildLeaves();
        if (result.status == LC_IntersectionStatus::Ok) {
            result.status = findJoins();
        }
        if (result.status == LC_IntersectionStatus::Ok) {
            result.status = findCorners();
        }
        std::vector<std::pair<std::size_t, std::size_t>> pairs;
        if (result.status == LC_IntersectionStatus::Ok) {
            result.status = candidatePairs(pairs);
        }
        if (result.status == LC_IntersectionStatus::Ok) {
            for (const auto& [i, j] : pairs) {
                result.status = solvePair(m_leaves[i], m_leaves[j]);
                if (result.status != LC_IntersectionStatus::Ok) {
                    break;
                }
            }
        }
        if (result.status == LC_IntersectionStatus::Ok) {
            result.intersections = deduplicated();
        }
        result.work = m_work;
        result.work.generatedLeaves = m_leaves.size();
        result.hasFailureDomain = m_hasFailureDomain;
        result.failureDomain = m_failureDomain;
        result.failureDepth = m_failureDepth;
        return result;
    }

private:
    struct Join {
        std::size_t from;
        std::size_t to;
        RS_Vector point;
    };

    bool validSegments() const {
        const std::size_t branches = m_curves.branchCount();
        for (std::size_t i = 0; i < m_segments.size(); ++i) {
            const LC_ParametricSegment& s = m_segments[i];
            if (s.branch >= branches || !(s.t0 < s.t1) || !std::isfinite(s.t0) || !std::isfinite(s.t1) ||
                (i > 0 && s.branch < m_segments[i - 1].branch)) {
                return false;
            }
        }
        return !m_segments.empty();
    }

    bool bound(const std::size_t segment, const double a, const double b, Bounds& out) const {
        return m_curves.bound(segment, a, b, out.x, out.y, out.dx, out.dy) && out.x.isValid() && out.y.isValid() &&
               out.dx.isValid() && out.dy.isValid();
    }

    /** Leaves in branch order, each monotone or no wider than the tolerance. */
    LC_IntersectionStatus buildLeaves() {
        m_branchLeaves.assign(m_curves.branchCount(), 0);
        for (std::size_t s = 0; s < m_segments.size(); ++s) {
            struct Box {
                double a;
                double b;
                unsigned depth;
            };
            std::vector<Box> stack{{m_segments[s].t0, m_segments[s].t1, 0}};
            while (!stack.empty()) {
                const Box box = stack.back();
                stack.pop_back();
                m_work.deepestPreparation = std::max(m_work.deepestPreparation, box.depth);
                Bounds bounds;
                const bool bounded = bound(s, box.a, box.b, bounds);
                bool monotone = bounded && isMonotone(bounds.dx, bounds.dy);
                if (bounded && !monotone && !m_options.allowSubToleranceSelfLoops) {
                    if (!consumePair(m_work.certificateBoxPairs)) {
                        return LC_IntersectionStatus::LimitExceeded;
                    }
                    const LC_Interval requested = LC_Interval::hull(box.a, box.b);
                    const auto certificate = m_curves.certifyInjective(s, requested);
                    if (certificate.available) {
                        if (certificate.segment != s || !certificate.parameter.isValid() ||
                            certificate.parameter.lo() > box.a || certificate.parameter.hi() < box.b ||
                            certificate.parameter.lo() < m_segments[s].t0 ||
                            certificate.parameter.hi() > m_segments[s].t1) {
                            return LC_IntersectionStatus::InvalidInput;
                        }
                        monotone = true;
                    }
                }
                const bool small = bounded && std::hypot(bounds.x.width(), bounds.y.width()) <= m_options.tolerance;
                if (monotone || (small && m_options.allowSubToleranceSelfLoops)) {
                    if (m_leaves.size() >= m_options.maxLeaves) {
                        return LC_IntersectionStatus::LimitExceeded;
                    }
                    const std::size_t branch = m_segments[s].branch;
                    m_leaves.push_back(Leaf{s, branch, m_branchLeaves[branch]++, box.a, box.b, monotone, false, bounds.x,
                                            bounds.y, bounds.dx, bounds.dy});
                    continue;
                }
                const double half = box.a + 0.5 * (box.b - box.a);
                if (box.depth >= m_options.maxLeafDepth || !(half > box.a && half < box.b)) {
                    return LC_IntersectionStatus::AmbiguousTopology;
                }
                stack.push_back({half, box.b, box.depth + 1});
                stack.push_back({box.a, half, box.depth + 1});
            }
        }
        return LC_IntersectionStatus::Ok;
    }

    /** Where a branch runs on into another (or itself): a place, not a crossing. */
    LC_IntersectionStatus findJoins() {
        for (std::size_t branch = 0; branch < m_curves.branchCount(); ++branch) {
            const std::ptrdiff_t next = m_curves.next(branch);
            if (next < 0) {
                continue;
            }
            if (static_cast<std::size_t>(next) >= m_curves.branchCount()) {
                return LC_IntersectionStatus::InvalidInput;
            }
            std::size_t last = m_segments.size();
            for (std::size_t s = 0; s < m_segments.size(); ++s) {
                last = (m_segments[s].branch == branch) ? s : last;
            }
            RS_Vector point;
            RS_Vector derivative;
            if (last == m_segments.size() || !m_curves.evaluate(last, m_segments[last].t1, point, derivative) ||
                !isFinite(point)) {
                return LC_IntersectionStatus::InvalidInput;
            }
            m_joins.push_back(Join{branch, static_cast<std::size_t>(next), point});
        }
        return LC_IntersectionStatus::Ok;
    }

    /** Adjacent segments not proved jointly monotone may intersect again. */
    LC_IntersectionStatus findCorners() {
        for (std::size_t i = 0; i + 1 < m_leaves.size(); ++i) {
            const Leaf& p = m_leaves[i];
            const Leaf& q = m_leaves[i + 1];
            if (p.branch != q.branch || p.segment == q.segment || jointlyMonotone(p.dx, p.dy, q.dx, q.dy)) {
                continue;
            }
            RS_Vector point;
            RS_Vector derivative;
            if (!m_curves.evaluate(p.segment, p.b, point, derivative) ||
                !isFinite(point)) {
                return LC_IntersectionStatus::InvalidInput;
            }
            m_leaves[i].cornerNext = true;
            m_corners.push_back(Corner{p.segment, q.segment, point});
        }
        return LC_IntersectionStatus::Ok;
    }

    bool hasPredecessor(const std::size_t branch) const {
        return std::any_of(m_joins.begin(), m_joins.end(), [branch](const Join& j) { return j.to == branch; });
    }

    /** Consecutive leaves of a branch, either side of a corner (findCorners()). */
    bool atCorner(const Leaf& p, const Leaf& q) const {
        if (p.branch != q.branch || (p.order + 1 != q.order && q.order + 1 != p.order)) {
            return false;
        }
        const Leaf& first = (p.order < q.order) ? p : q;
        return first.cornerNext;
    }

    /** Skip neighbours in strict mode only when their combined path is monotone. */
    bool adjacent(const Leaf& p, const Leaf& q) const {
        const bool safeToSkip = m_options.allowSubToleranceSelfLoops ||
                                jointlyMonotone(p.dx, p.dy, q.dx, q.dy);
        if (p.branch == q.branch && (p.order + 1 == q.order || q.order + 1 == p.order)) {
            return !atCorner(p, q) && safeToSkip;
        }
        for (const Join& j : m_joins) {
            const std::size_t lastOfFrom = m_branchLeaves[j.from] - 1;
            if ((p.branch == j.from && p.order == lastOfFrom && q.branch == j.to && q.order == 0) ||
                (q.branch == j.from && q.order == lastOfFrom && p.branch == j.to && p.order == 0)) {
                return safeToSkip;
            }
        }
        return false;
    }

    bool consumePair(std::size_t& phaseCount) {
        if (m_work.totalBoxPairs >= m_options.maxBoxPairs) {
            return false;
        }
        // Each phase count is at most the total, so both increments are representable.
        ++m_work.totalBoxPairs;
        ++phaseCount;
        return true;
    }

    /**
     * Pairs of leaves whose bounds come within the tolerance, other than a
     * leaf with itself or its neighbours; a balanced box hierarchy prunes on
     * both axes before leaf pairs are retained in a fixed order.
     */
    LC_IntersectionStatus candidatePairs(std::vector<std::pair<std::size_t, std::size_t>>& pairs) {
        if (m_leaves.size() < 2 || m_options.anchoredBranches == 0) {
            return LC_IntersectionStatus::Ok;
        }
        struct Node {
            LC_Interval x;
            LC_Interval y;
            std::size_t count;
            std::size_t leaf;
            std::size_t firstLeaf;
            std::size_t lastLeaf;
            std::size_t branch;
            double a;
            double b;
            bool singleBranch;
            bool anchored;
            std::size_t left{0};
            std::size_t right{0};
        };
        const std::size_t count = m_leaves.size();
        std::vector<Node> nodes;
        std::vector<std::size_t> order;
        std::vector<std::array<double, 2>> keys;
        std::vector<Bounds> parameterBounds;
        if (count > nodes.max_size() || count - 1 > nodes.max_size() - count ||
            count > order.max_size() || count > keys.max_size() || count > parameterBounds.max_size() / 2) {
            return LC_IntersectionStatus::LimitExceeded;
        }
        nodes.reserve(count + (count - 1));
        order.resize(count);
        keys.resize(count);
        parameterBounds.resize(2 * count);
        const auto united = [](const Bounds& a, const Bounds& b) {
            return Bounds{LC_Interval::hull(a.x, b.x), LC_Interval::hull(a.y, b.y),
                          LC_Interval::hull(a.dx, b.dx), LC_Interval::hull(a.dy, b.dy)};
        };
        const auto centre = [](const LC_Interval& interval) {
            // Keys only partition the tree; an unbounded box must remain conservative, not yield a NaN key.
            return std::isfinite(interval.lo()) && std::isfinite(interval.hi())
                       ? 0.5 * interval.lo() + 0.5 * interval.hi() : 0.0;
        };
        for (std::size_t i = 0; i < count; ++i) {
            order[i] = i;
            keys[i] = {centre(m_leaves[i].x), centre(m_leaves[i].y)};
            parameterBounds[count + i] = Bounds{m_leaves[i].x, m_leaves[i].y, m_leaves[i].dx, m_leaves[i].dy};
        }
        for (std::size_t i = count - 1; i != 0; --i) {
            parameterBounds[i] = united(parameterBounds[2 * i], parameterBounds[2 * i + 1]);
        }
        const auto cachedBridge = [&](const std::size_t first, const std::size_t last) {
            // Original leaf order covers the complete intervening path, unlike spatial-tree descendants.
            Bounds all = parameterBounds[count + first];
            std::size_t left = count + first;
            std::size_t right = count + last + 1;
            while (left < right) {
                if ((left & 1u) != 0) {
                    all = united(all, parameterBounds[left++]);
                }
                if ((right & 1u) != 0) {
                    all = united(all, parameterBounds[--right]);
                }
                left /= 2;
                right /= 2;
            }
            return isMonotone(all.dx, all.dy) ||
                   (m_options.allowSubToleranceSelfLoops &&
                    std::hypot(all.x.width(), all.y.width()) <= m_options.tolerance);
        };
        const auto build = [&](auto&& self, const std::size_t first, const std::size_t last) -> std::size_t {
            const Leaf& leaf = m_leaves[order[first]];
            Node node{leaf.x, leaf.y, last - first, order[first], order[first], order[first],
                      leaf.branch, leaf.a, leaf.b, true, false};
            std::array<double, 2> low = keys[order[first]];
            std::array<double, 2> high = low;
            for (std::size_t i = first; i < last; ++i) {
                const std::size_t index = order[i];
                node.x = LC_Interval::hull(node.x, m_leaves[index].x);
                node.y = LC_Interval::hull(node.y, m_leaves[index].y);
                node.a = std::min(node.a, m_leaves[index].a);
                node.b = std::max(node.b, m_leaves[index].b);
                node.firstLeaf = std::min(node.firstLeaf, index);
                node.lastLeaf = std::max(node.lastLeaf, index);
                node.singleBranch = node.singleBranch && m_leaves[index].branch == node.branch;
                node.anchored = node.anchored || m_leaves[index].branch < m_options.anchoredBranches;
                for (std::size_t axis = 0; axis < 2; ++axis) {
                    low[axis] = std::min(low[axis], keys[index][axis]);
                    high[axis] = std::max(high[axis], keys[index][axis]);
                }
            }
            const std::size_t index = nodes.size();
            nodes.push_back(node);
            if (node.count > 1) {
                // Halved key extents cannot overflow, even for opposite-sign near-maximum coordinates.
                const std::size_t axis = (0.5 * high[1] - 0.5 * low[1] >
                                          0.5 * high[0] - 0.5 * low[0]) ? 1 : 0;
                const std::size_t half = first + node.count / 2;
                std::nth_element(order.begin() + first, order.begin() + half, order.begin() + last,
                                 [&](const std::size_t a, const std::size_t b) {
                    return std::make_pair(keys[a][axis], a) < std::make_pair(keys[b][axis], b);
                });
                const std::size_t left = self(self, first, half);
                const std::size_t right = self(self, half, last);
                nodes[index].left = left;
                nodes[index].right = right;
            }
            return index;
        };
        const std::size_t root = build(build, 0, count);

        // Balanced descent has at most twice the tree height's pending siblings, independent of pair density.
        std::array<std::pair<std::size_t, std::size_t>, 2 * std::numeric_limits<std::size_t>::digits + 1> pending;
        std::size_t pendingCount = 0;
        const auto push = [&](const std::size_t a, const std::size_t b) {
            if (pendingCount == pending.size()) {
                return false;
            }
            pending[pendingCount++] = {a, b};
            return true;
        };
        push(root, root);
        while (pendingCount != 0) {
            const auto [a, b] = pending[--pendingCount];
            const Node& p = nodes[a];
            const Node& q = nodes[b];
            if (a == b) {
                if (!p.anchored || p.count == 1) {
                    continue;
                }
                // These three disjoint pair sets enumerate each unordered leaf pair exactly once.
                if (!push(p.right, p.right) || !push(p.left, p.right) || !push(p.left, p.left)) {
                    return LC_IntersectionStatus::LimitExceeded;
                }
                continue;
            }
            if (!consumePair(m_work.candidateBoxPairs)) {
                return LC_IntersectionStatus::LimitExceeded;
            }
            if (!p.anchored && !q.anchored) {
                ++m_work.bvhUnanchoredPairs;
                continue;
            }
            if (gap(p.x, p.y, q.x, q.y) > m_options.tolerance) {
                ++m_work.bvhDisjointPairs;
                continue;
            }
            // Prove the whole intervening branch range, not just these spatial subsets.
            if (p.singleBranch && q.singleBranch && p.branch == q.branch &&
                (cachedBridge(std::min(p.firstLeaf, q.firstLeaf), std::max(p.lastLeaf, q.lastLeaf)) ||
                 bridgedRange(p.branch, std::min(p.a, q.a), std::max(p.b, q.b)))) {
                ++m_work.bvhMonotonePathPrunes;
                continue;
            }
            if (p.count == 1 && q.count == 1) {
                ++m_work.bvhLeafCandidates;
                const std::size_t first = std::min(p.leaf, q.leaf);
                const std::size_t second = std::max(p.leaf, q.leaf);
                if (!adjacent(m_leaves[first], m_leaves[second])) {
                    pairs.emplace_back(first, second);
                }
            }
            else if (q.count == 1 || (p.count > 1 && p.count >= q.count)) {
                ++m_work.bvhExpandedPairs;
                if (!push(p.right, b) || !push(p.left, b)) {
                    return LC_IntersectionStatus::LimitExceeded;
                }
            } else {
                ++m_work.bvhExpandedPairs;
                if (!push(a, q.right) || !push(a, q.left)) {
                    return LC_IntersectionStatus::LimitExceeded;
                }
            }
        }
        std::sort(pairs.begin(), pairs.end());
        return LC_IntersectionStatus::Ok;
    }

    /** Approximate mode may absorb a join neighborhood; strict mode cannot assume uniqueness there. */
    bool insideJoin(const Leaf& p, const Bounds& bp, const Leaf& q, const Bounds& bq) const {
        if (!m_options.allowSubToleranceSelfLoops) {
            return false;
        }
        const double radius = 2.0 * m_options.tolerance;
        for (const Corner& c : m_corners) {
            const bool between = (p.segment == c.before && q.segment == c.after) ||
                                 (q.segment == c.before && p.segment == c.after);
            if (between && farthest(bp.x, bp.y, c.point) <= radius && farthest(bq.x, bq.y, c.point) <= radius) {
                return true;
            }
        }
        for (const Join& j : m_joins) {
            const bool between = (p.branch == j.from && q.branch == j.to) || (p.branch == j.to && q.branch == j.from);
            if (between && farthest(bp.x, bp.y, j.point) <= radius && farthest(bq.x, bq.y, j.point) <= radius) {
                return true;
            }
        }
        return false;
    }

    struct Pair {
        double a0;
        double a1;
        double b0;
        double b1;
        unsigned depth;
    };

    LC_IntersectionStatus solvePair(const Leaf& p, const Leaf& q) {
        const bool corner = atCorner(p, q);
        std::vector<Pair> stack{{p.a, p.b, q.a, q.b, 0}};
        const auto recordFailure = [&](const Pair& box) {
            m_hasFailureDomain = true;
            m_failureDomain = {p.segment, q.segment, LC_Interval::hull(box.a0, box.a1), LC_Interval::hull(box.b0, box.b1)};
            m_failureDepth = box.depth;
        };
        const bool neighbours = (p.branch == q.branch &&
                                 (p.order + 1 == q.order || q.order + 1 == p.order)) ||
                                std::any_of(m_joins.begin(), m_joins.end(), [&](const Join& join) {
                                    const std::size_t last = m_branchLeaves[join.from] - 1;
                                    return (p.branch == join.from && p.order == last &&
                                            q.branch == join.to && q.order == 0) ||
                                           (q.branch == join.from && q.order == last &&
                                            p.branch == join.to && p.order == 0);
                                });
        const auto analyticExclusion = [&](const Pair& box, bool& excluded) {
            excluded = false;
            if (!consumePair(m_work.certificateBoxPairs)) {
                recordFailure(box);
                return LC_IntersectionStatus::LimitExceeded;
            }
            const LC_IntersectionDomain domain{p.segment, q.segment, LC_Interval::hull(box.a0, box.a1),
                                               LC_Interval::hull(box.b0, box.b1)};
            const auto certificate = m_curves.certifyIntersection(domain);
            if (certificate.outcome == LC_AnalyticIntersectionCertificate::Outcome::Excluded) {
                const auto& proof = certificate.proofDomain;
                if (certificate.proof != LC_IntersectionProof::AnalyticExclusion ||
                    proof.segmentA != domain.segmentA || proof.segmentB != domain.segmentB ||
                    !proof.parameterA.isValid() || !proof.parameterB.isValid() ||
                    proof.parameterA.lo() > box.a0 || proof.parameterA.hi() < box.a1 ||
                    proof.parameterB.lo() > box.b0 || proof.parameterB.hi() < box.b1 ||
                    proof.parameterA.lo() < m_segments[p.segment].t0 ||
                    proof.parameterA.hi() > m_segments[p.segment].t1 ||
                    proof.parameterB.lo() < m_segments[q.segment].t0 ||
                    proof.parameterB.hi() > m_segments[q.segment].t1) {
                    return LC_IntersectionStatus::InvalidInput;
                }
                excluded = true;
            }
            return LC_IntersectionStatus::Ok;
        };
        const auto joinedSegments = [&](std::size_t a, std::size_t b) {
            const auto& first = m_segments[a];
            const auto& second = m_segments[b];
            if (first.branch == second.branch && a + 1 == b) return true;
            const bool last = a + 1 == m_segments.size() || m_segments[a + 1].branch != first.branch;
            const bool firstOfBranch = b == 0 || m_segments[b - 1].branch != second.branch;
            return last && firstOfBranch && m_curves.next(first.branch) == static_cast<std::ptrdiff_t>(second.branch);
        };
        const bool linkedSegments = p.segment != q.segment &&
            (joinedSegments(p.segment, q.segment) || joinedSegments(q.segment, p.segment));
        if (!m_options.allowSubToleranceSelfLoops && neighbours) {
            bool excluded = false;
            const auto status = analyticExclusion({p.a, p.b, q.a, q.b, 0}, excluded);
            if (status != LC_IntersectionStatus::Ok || excluded) return status;
        }
        while (!stack.empty()) {
            if (!consumePair(m_work.refinementBoxPairs)) {
                recordFailure(stack.back());
                return LC_IntersectionStatus::LimitExceeded;
            }
            const Pair box = stack.back();
            stack.pop_back();
            m_work.deepestPairRefinement = std::max(m_work.deepestPairRefinement, box.depth);
            Bounds bp;
            Bounds bq;
            if (!bound(p.segment, box.a0, box.a1, bp) || !bound(q.segment, box.b0, box.b1, bq)) {
                return LC_IntersectionStatus::AmbiguousTopology;
            }
            if (gap(bp.x, bp.y, bq.x, bq.y) > 0.0 || insideJoin(p, bp, q, bq) || bridged(p, q, box)) {
                continue;
            }
            if (!m_options.allowSubToleranceSelfLoops && linkedSegments && box.depth > 0 && box.depth % 4 == 0) {
                bool excluded = false;
                const auto status = analyticExclusion(box, excluded);
                if (status != LC_IntersectionStatus::Ok) return status;
                if (excluded) continue;
            }
            RS_Vector pointP;
            RS_Vector derivativeP;
            RS_Vector pointQ;
            RS_Vector derivativeQ;
            const LC_Interval parameterA = LC_Interval::hull(box.a0, box.a1);
            const LC_Interval parameterB = LC_Interval::hull(box.b0, box.b1);
            if (m_curves.evaluate(p.segment, mid(parameterA), pointP, derivativeP) &&
                m_curves.evaluate(q.segment, mid(parameterB), pointQ, derivativeQ) && isFinite(pointP) && isFinite(pointQ) &&
                isFinite(derivativeP) && isFinite(derivativeQ) &&
                separatedByTangentNormal(bp, bq, pointP, pointQ, derivativeP, derivativeQ, parameterA, parameterB)) {
                ++m_work.orientedProjectionExclusions;
                continue;
            }
            // Pair indices follow branch order. Locally monotone sides can only share their endpoint.
            if (corner && box.a1 == p.b && box.b0 == q.a && jointlyMonotone(bp.dx, bp.dy, bq.dx, bq.dy)) {
                RS_Vector end;
                RS_Vector start;
                RS_Vector derivative;
                if (!m_curves.evaluate(p.segment, p.b, end, derivative) ||
                    !m_curves.evaluate(q.segment, q.a, start, derivative)) {
                    return LC_IntersectionStatus::InvalidInput;
                }
                // Fitted offset joins may only be tolerance-close, not exactly shared.
                if (end.x == start.x && end.y == start.y) {
                    continue;
                }
            }
            const double sizeP = std::hypot(bp.x.width(), bp.y.width());
            const double sizeQ = std::hypot(bq.x.width(), bq.y.width());
            {
                const Krawczyk k = krawczyk(p, q, box);
                if (k == Krawczyk::NoRoot) {
                    continue;
                }
                if (k == Krawczyk::Unique) {
                    const LC_IntersectionStatus status = refineAndRecord(p, q, box);
                    if (status != LC_IntersectionStatus::Ok) {
                        return status;
                    }
                    continue;
                }
            }
            if (box.depth >= m_options.maxDepth) {
                if (!m_options.allowSubToleranceSelfLoops && linkedSegments) {
                    bool excluded = false;
                    const auto status = analyticExclusion(box, excluded);
                    if (status != LC_IntersectionStatus::Ok) return status;
                    if (excluded) continue;
                }
                recordFailure(box);
                if (corner) {
                    return LC_IntersectionStatus::LimitExceeded;
                }
                const LC_IntersectionStatus status = classifyContact(p, q, box);
                if (status != LC_IntersectionStatus::Ok) {
                    return status;
                }
                continue;
            }
            // Periodically balance parameter progress when image bounds hit the numeric floor.
            const bool splitP = box.depth % 4 == 3
                ? (box.a1 - box.a0) / (p.b - p.a) >= (box.b1 - box.b0) / (q.b - q.a)
                : sizeP >= sizeQ;
            if (splitP) {
                const double h = box.a0 + 0.5 * (box.a1 - box.a0);
                stack.push_back({box.a0, h, box.b0, box.b1, box.depth + 1});
                stack.push_back({h, box.a1, box.b0, box.b1, box.depth + 1});
            }
            else {
                const double h = box.b0 + 0.5 * (box.b1 - box.b0);
                stack.push_back({box.a0, box.a1, box.b0, h, box.depth + 1});
                stack.push_back({box.a0, box.a1, h, box.b1, box.depth + 1});
            }
        }
        return LC_IntersectionStatus::Ok;
    }

    /**
     * Two boxes of one branch with the stretch between them monotone, or within
     * the tolerance, across its segments too: nothing there crosses, beyond a
     * loop too small to resolve, as where the branch all but stops.
     */
    bool bridged(const Leaf& p, const Leaf& q, const Pair& box) const {
        if (p.branch != q.branch) {
            return false;
        }
        return bridgedRange(p.branch, std::min(box.a0, box.b0), std::max(box.a1, box.b1));
    }

    bool bridgedRange(const std::size_t branch, const double lo, const double hi) const {
        Bounds all;
        bool any = false;
        for (std::size_t k = 0; k < m_segments.size(); ++k) {
            const LC_ParametricSegment& seg = m_segments[k];
            // A span touching only the range boundary has no interval to bound.
            if (seg.branch != branch || seg.t1 <= lo || seg.t0 >= hi) {
                continue;
            }
            Bounds b;
            if (!bound(k, std::max(lo, seg.t0), std::min(hi, seg.t1), b)) {
                return false;
            }
            if (!any) {
                all = b;
                any = true;
                continue;
            }
            all.x = LC_Interval::hull(all.x, b.x);
            all.y = LC_Interval::hull(all.y, b.y);
            all.dx = LC_Interval::hull(all.dx, b.dx);
            all.dy = LC_Interval::hull(all.dy, b.dy);
        }
        return any &&
               (isMonotone(all.dx, all.dy) ||
                (m_options.allowSubToleranceSelfLoops &&
                 std::hypot(all.x.width(), all.y.width()) <= m_options.tolerance));
    }

    enum class Krawczyk {
        NoRoot,
        Unique,
        Undecided
    };

    /**
     * The Krawczyk operator for F(t, u) = A(t) - B(u) over the box, slightly
     * inflated within the segments so a root on its edge is still proved: no
     * root when it misses the box, exactly one when it maps into its interior.
     */
    Krawczyk krawczyk(const Leaf& p, const Leaf& q, const Pair& box) const {
        const LC_ParametricSegment& sp = m_segments[p.segment];
        const LC_ParametricSegment& sq = m_segments[q.segment];
        const double ea = 1e-3 * (box.a1 - box.a0);
        const double eb = 1e-3 * (box.b1 - box.b0);
        const LC_Interval t = LC_Interval::hull(std::max(sp.t0, box.a0 - ea), std::min(sp.t1, box.a1 + ea));
        const LC_Interval u = LC_Interval::hull(std::max(sq.t0, box.b0 - eb), std::min(sq.t1, box.b1 + eb));
        Bounds bp;
        Bounds bq;
        if (!bound(p.segment, t.lo(), t.hi(), bp) || !bound(q.segment, u.lo(), u.hi(), bq)) {
            return Krawczyk::Undecided;
        }
        const double mt = mid(t);
        const double mu = mid(u);
        RS_Vector a;
        RS_Vector da;
        RS_Vector b;
        RS_Vector db;
        if (!m_curves.evaluate(p.segment, mt, a, da) || !m_curves.evaluate(q.segment, mu, b, db) || !isFinite(a) ||
            !isFinite(b) || !isFinite(da) || !isFinite(db)) {
            return Krawczyk::Undecided;
        }
        // Jm = [da, -db], and its inverse Y
        const double det = -da.x * db.y + db.x * da.y;
        if (!(std::abs(det) > 1e-12 * da.magnitude() * db.magnitude())) {
            return Krawczyk::Undecided;
        }
        const double y00 = -db.y / det;
        const double y01 = db.x / det;
        const double y10 = -da.y / det;
        const double y11 = da.x / det;
        // F(m) with a margin for evaluation error
        const double margin = 64.0 * g_eps * (std::abs(a.x) + std::abs(a.y) + std::abs(b.x) + std::abs(b.y));
        const LC_Interval fx = LC_Interval::hull(a.x - b.x - margin, a.x - b.x + margin);
        const LC_Interval fy = LC_Interval::hull(a.y - b.y - margin, a.y - b.y + margin);
        const auto pt = [](const double v) { return LC_Interval::point(v); };
        // M = I - Y J with J = [[A'x, -B'x], [A'y, -B'y]] over the box
        const LC_Interval m00 = pt(1.0) - (pt(y00) * bp.dx + pt(y01) * bp.dy);
        const LC_Interval m01 = pt(0.0) - (pt(y00) * (-bq.dx) + pt(y01) * (-bq.dy));
        const LC_Interval m10 = pt(0.0) - (pt(y10) * bp.dx + pt(y11) * bp.dy);
        const LC_Interval m11 = pt(1.0) - (pt(y10) * (-bq.dx) + pt(y11) * (-bq.dy));
        const LC_Interval dt = t - pt(mt);
        const LC_Interval du = u - pt(mu);
        const LC_Interval kt = pt(mt) - (pt(y00) * fx + pt(y01) * fy) + (m00 * dt + m01 * du);
        const LC_Interval ku = pt(mu) - (pt(y10) * fx + pt(y11) * fy) + (m10 * dt + m11 * du);
        if (!kt.isValid() || !ku.isValid()) {
            return Krawczyk::Undecided;
        }
        if (!intersect(kt, t).isValid() || !intersect(ku, u).isValid()) {
            return Krawczyk::NoRoot;
        }
        if (kt.lo() > t.lo() && kt.hi() < t.hi() && ku.lo() > u.lo() && ku.hi() < u.hi()) {
            return Krawczyk::Unique;
        }
        return Krawczyk::Undecided;
    }

    /** Newton steps from the box centre for a root proved unique there. */
    LC_IntersectionStatus refineAndRecord(const Leaf& p, const Leaf& q, const Pair& box) {
        const LC_ParametricSegment& sp = m_segments[p.segment];
        const LC_ParametricSegment& sq = m_segments[q.segment];
        const double ea = 1e-3 * (box.a1 - box.a0);
        const double eb = 1e-3 * (box.b1 - box.b0);
        const double t0 = std::max(sp.t0, box.a0 - ea);
        const double t1 = std::min(sp.t1, box.a1 + ea);
        const double u0 = std::max(sq.t0, box.b0 - eb);
        const double u1 = std::min(sq.t1, box.b1 + eb);
        double t = 0.5 * (t0 + t1);
        double u = 0.5 * (u0 + u1);
        RS_Vector a;
        RS_Vector da;
        RS_Vector b;
        RS_Vector db;
        for (int iteration = 0; iteration < 60; ++iteration) {
            if (!m_curves.evaluate(p.segment, t, a, da) || !m_curves.evaluate(q.segment, u, b, db)) {
                return LC_IntersectionStatus::AmbiguousTopology;
            }
            const RS_Vector f = a - b;
            const double det = -da.x * db.y + db.x * da.y;
            if (!(det != 0.0) || !std::isfinite(det)) {
                break;
            }
            const double stepT = (-db.y * f.x + db.x * f.y) / det;
            const double stepU = (-da.y * f.x + da.x * f.y) / det;
            const double nextT = std::clamp(t - stepT, t0, t1);
            const double nextU = std::clamp(u - stepU, u0, u1);
            if (nextT == t && nextU == u) {
                break;
            }
            t = nextT;
            u = nextU;
        }
        if (!m_curves.evaluate(p.segment, t, a, da) || !m_curves.evaluate(q.segment, u, b, db)) {
            return LC_IntersectionStatus::AmbiguousTopology;
        }
        if (a.distanceTo(b) > m_options.tolerance) {
            return LC_IntersectionStatus::AmbiguousTopology; // the proved root was not reached
        }
        record(p, t, q, u, (a + b) * 0.5, LC_ParametricIntersection::Kind::Transverse);
        return LC_IntersectionStatus::Ok;
    }

    /**
     * A box the Krawczyk test could not decide down to the finest size: the
     * branches are tangent there, or nearly so, or retrace each other. From the
     * nearest pair of points, a contact within the tolerance is a crossing when
     * the second branch changes sides of the first's tangent across it and a
     * tangency when it does not; a branch that stays within the tolerance on
     * both sides retraces the other, which is ambiguous, and so is a box whose
     * branches do not come that close. Two branch ends that meet are an end
     * contact.
     */
    LC_IntersectionStatus classifyContact(const Leaf& p, const Leaf& q, const Pair& box) {
        const LC_ParametricSegment& sq = m_segments[q.segment];
        RS_Vector a;
        RS_Vector da;
        RS_Vector b;
        RS_Vector db;
        // Two branch ends that meet, as the ends of an open curve that looks
        // closed, are an end contact however they meet: where they are
        // tangent the nearest pair below is not found, nor a side.
        for (const double endA : {box.a0, box.a1}) {
            for (const double endB : {box.b0, box.b1}) {
                if (m_curves.evaluate(p.segment, endA, a, da) && m_curves.evaluate(q.segment, endB, b, db) &&
                    isFinite(a) && isFinite(da) && isFinite(b) && isFinite(db) &&
                    a.distanceTo(b) <= m_options.tolerance && atBranchEnd(p.segment, endA) &&
                    atBranchEnd(q.segment, endB)) {
                    const RS_Vector contact = (a + b) * 0.5;
                    if (!isFinite(contact)) {
                        return LC_IntersectionStatus::AmbiguousTopology;
                    }
                    record(p, endA, q, endB, contact, LC_ParametricIntersection::Kind::Endpoint);
                    return LC_IntersectionStatus::Ok;
                }
            }
        }
        double t = 0.5 * (box.a0 + box.a1);
        double u = 0.5 * (box.b0 + box.b1);
        // Gauss-Newton towards the nearest pair within the two leaves
        for (int iteration = 0; iteration < 40; ++iteration) {
            if (!std::isfinite(t) || !std::isfinite(u) || !m_curves.evaluate(p.segment, t, a, da) ||
                !m_curves.evaluate(q.segment, u, b, db) || !isFinite(a) || !isFinite(da) || !isFinite(b) ||
                !isFinite(db)) {
                return LC_IntersectionStatus::AmbiguousTopology;
            }
            const RS_Vector f = a - b;
            const double h00 = da.squared();
            const double h01 = -RS_Vector::dotP(da, db);
            const double h11 = db.squared();
            const double g0 = RS_Vector::dotP(da, f);
            const double g1 = -RS_Vector::dotP(db, f);
            const double det = h00 * h11 - h01 * h01;
            if (!(det > 0.0) || !std::isfinite(det)) {
                break;
            }
            const double trialT = t - (h11 * g0 - h01 * g1) / det;
            const double trialU = u - (h00 * g1 - h01 * g0) / det;
            if (!std::isfinite(trialT) || !std::isfinite(trialU)) {
                return LC_IntersectionStatus::AmbiguousTopology;
            }
            const double nextT = std::clamp(trialT, p.a, p.b);
            const double nextU = std::clamp(trialU, q.a, q.b);
            if (nextT == t && nextU == u) {
                break;
            }
            t = nextT;
            u = nextU;
        }
        if (!std::isfinite(t) || !std::isfinite(u) || !m_curves.evaluate(p.segment, t, a, da) ||
            !m_curves.evaluate(q.segment, u, b, db) || !isFinite(a) || !isFinite(da) || !isFinite(b) || !isFinite(db)) {
            return LC_IntersectionStatus::AmbiguousTopology;
        }
        const double tolerance = m_options.tolerance;
        const double distance = a.distanceTo(b);
        const double speedA = da.magnitude();
        const double speedB = db.magnitude();
        const RS_Vector contact = (a + b) * 0.5;
        if (!std::isfinite(distance) || distance > tolerance || !(speedA > 0.0) || !std::isfinite(speedA) ||
            !(speedB > 0.0) || !std::isfinite(speedB) || !isFinite(contact)) {
            return LC_IntersectionStatus::AmbiguousTopology;
        }
        const double initialStep = 8.0 * tolerance / speedB;
        if (!(initialStep > 0.0) || !std::isfinite(initialStep)) {
            return LC_IntersectionStatus::AmbiguousTopology;
        }
        // Which side of the first branch the second is on, on either side of
        // the contact: stepping away along it until they are more than the
        // tolerance apart, beyond the leaf if need be. Branches that meet at a
        // shallow angle part slowly: if they stay within the tolerance over the
        // whole segment, the side furthest from the first above rounding noise
        // decides. Staying within the noise is retracing.
        const double noise = 1024.0 * g_eps * (std::abs(a.x) + std::abs(a.y) + std::abs(b.x) + std::abs(b.y));
        if (!std::isfinite(noise)) {
            return LC_IntersectionStatus::AmbiguousTopology;
        }
        // Enough doublings to span every positive double, including subnormals.
        constexpr int maxContactSteps = std::numeric_limits<double>::max_exponent -
                                        std::numeric_limits<double>::min_exponent +
                                        std::numeric_limits<double>::digits + 1;
        int sides[2] = {0, 0};
        double farthest[2] = {0.0, 0.0};
        // how far along the second branch the contact reaches, on each side
        double reach[2] = {q.a, q.b};
        for (int k = 0; k < 2; ++k) {
            const double direction = (k == 0) ? -1.0 : 1.0;
            double step = initialStep;
            bool finished = false;
            for (int iteration = 0; iteration < maxContactSteps; ++iteration) {
                const double s = u + direction * step;
                if (!std::isfinite(s)) {
                    return LC_IntersectionStatus::AmbiguousTopology;
                }
                if (s < sq.t0 || s > sq.t1) {
                    finished = true;
                    break;
                }
                reach[k] = s;
                double side = 0.0;
                if (!sideOf(p, t, q.segment, s, side)) {
                    return LC_IntersectionStatus::AmbiguousTopology;
                }
                if (std::abs(side) > std::abs(farthest[k])) {
                    farthest[k] = side;
                }
                if (std::abs(side) > tolerance) {
                    sides[k] = side > 0.0 ? 1 : -1;
                    finished = true;
                    break;
                }
                // A positive step may round s back to u; let it grow until representable.
                const double nextStep = 2.0 * step;
                if (!std::isfinite(nextStep) || !(nextStep > step)) {
                    return LC_IntersectionStatus::AmbiguousTopology;
                }
                step = nextStep;
            }
            if (!finished) {
                return LC_IntersectionStatus::LimitExceeded;
            }
            if (sides[k] == 0 && std::abs(farthest[k]) > noise) {
                sides[k] = farthest[k] > 0.0 ? 1 : -1;
            }
        }
        if (sides[0] == 0 && sides[1] == 0) {
            return LC_IntersectionStatus::AmbiguousTopology; // retraced
        }
        const bool crosses = sides[0] != 0 && sides[1] != 0 && sides[0] != sides[1];
        record(p, t, q, u, contact,
               crosses ? LC_ParametricIntersection::Kind::Transverse : LC_ParametricIntersection::Kind::Tangent,
               reach[0], reach[1], distance);
        return LC_IntersectionStatus::Ok;
    }

    /**
     * The signed distance of the second branch's point at @p s from the first
     * branch, found by Newton steps from @p t within the segment of leaf @p p:
     * positive on the first branch's left.
     */
    bool sideOf(const Leaf& p, double t, const std::size_t segment, const double s, double& side) const {
        const LC_ParametricSegment& sp = m_segments[p.segment];
        RS_Vector c;
        RS_Vector dc;
        if (!std::isfinite(t) || !std::isfinite(s) || !m_curves.evaluate(segment, s, c, dc) || !isFinite(c) ||
            !isFinite(dc)) {
            return false;
        }
        RS_Vector a;
        RS_Vector da;
        for (int iteration = 0; iteration < 30; ++iteration) {
            if (!m_curves.evaluate(p.segment, t, a, da) || !isFinite(a) || !isFinite(da)) {
                return false;
            }
            const double squaredSpeed = da.squared();
            if (!(squaredSpeed > 0.0) || !std::isfinite(squaredSpeed)) {
                return false;
            }
            const double trial = t + RS_Vector::dotP(c - a, da) / squaredSpeed;
            if (!std::isfinite(trial)) {
                return false;
            }
            const double next = std::clamp(trial, sp.t0, sp.t1);
            if (next == t) {
                break;
            }
            t = next;
        }
        if (!m_curves.evaluate(p.segment, t, a, da) || !isFinite(a) || !isFinite(da)) {
            return false;
        }
        const double speed = da.magnitude();
        if (!(speed > 0.0) || !std::isfinite(speed)) {
            return false;
        }
        side = (da.x * (c.y - a.y) - da.y * (c.x - a.x)) / speed;
        return std::isfinite(side);
    }

    /** The start of a branch's first segment, or the end of its last. */
    bool atBranchEnd(const std::size_t segment, const double t) const {
        const LC_ParametricSegment& s = m_segments[segment];
        const bool firstOfBranch = segment == 0 || m_segments[segment - 1].branch != s.branch;
        const bool lastOfBranch = segment + 1 == m_segments.size() || m_segments[segment + 1].branch != s.branch;
        return (firstOfBranch && t == s.t0) || (lastOfBranch && t == s.t1);
    }

    /** A free end of a branch: its start with no branch running into it, or its end running into none. */
    bool atFreeEnd(const std::size_t segment, const RS_Vector& point) const {
        const LC_ParametricSegment& s = m_segments[segment];
        const bool firstOfBranch = segment == 0 || m_segments[segment - 1].branch != s.branch;
        const bool lastOfBranch = segment + 1 == m_segments.size() || m_segments[segment + 1].branch != s.branch;
        RS_Vector end;
        RS_Vector derivative;
        if (firstOfBranch && !hasPredecessor(s.branch) && m_curves.evaluate(segment, s.t0, end, derivative) &&
            end.distanceTo(point) <= m_options.tolerance) {
            return true;
        }
        return lastOfBranch && m_curves.next(s.branch) < 0 && m_curves.evaluate(segment, s.t1, end, derivative) &&
               end.distanceTo(point) <= m_options.tolerance;
    }

    /**
     * A report, with the parameter range [reachLo, reachHi] of q's branch over
     * which a tangent contact stays within the tolerance, and the distance
     * between the branches there.
     */
    void record(const Leaf& p, const double t, const Leaf& q, const double u, const RS_Vector& point,
                LC_ParametricIntersection::Kind kind, const double reachLo, const double reachHi,
                const double distance) {
        if (atFreeEnd(p.segment, point) || atFreeEnd(q.segment, point)) {
            kind = LC_ParametricIntersection::Kind::Endpoint;
        }
        Found f{{p.branch, t, q.branch, u, point, kind, {}, {}, {}}, q.branch, reachLo, reachHi, distance};
        LC_ParametricIntersection& x = f.x;
        if (std::make_pair(x.branchB, x.parameterB) < std::make_pair(x.branchA, x.parameterA)) {
            std::swap(x.branchA, x.branchB);
            std::swap(x.parameterA, x.parameterB);
        }
        x.point.z = 0.0;
        m_found.push_back(f);
    }

    void record(const Leaf& p, const double t, const Leaf& q, const double u, const RS_Vector& point,
                const LC_ParametricIntersection::Kind kind) {
        record(p, t, q, u, point, kind, u, u, 0.0);
    }

    /**
     * One entry per incidence: reports of the same pair of branches whose
     * points lie within the tolerance and whose parameters on each branch
     * agree to within what that distance allows are one, found from several
     * boxes or leaves. Distinct parameter occurrences at one point stay apart.
     */
    std::vector<LC_ParametricIntersection> deduplicated() const {
        std::vector<Found> sorted = m_found;
        const auto key = [](const Found& f) {
            return std::make_tuple(f.x.branchA, f.x.parameterA, f.x.branchB, f.x.parameterB);
        };
        std::sort(sorted.begin(), sorted.end(), [&key](const Found& l, const Found& r) { return key(l) < key(r); });
        const auto rank = [](const LC_ParametricIntersection::Kind kind) {
            return kind == LC_ParametricIntersection::Kind::Endpoint     ? 2
                   : kind == LC_ParametricIntersection::Kind::Transverse ? 1
                                                                         : 0;
        };
        std::vector<LC_ParametricIntersection> result;
        std::vector<bool> merged(sorted.size(), false);
        for (std::size_t i = 0; i < sorted.size(); ++i) {
            if (merged[i]) {
                continue;
            }
            Found x = sorted[i];
            for (bool grew = true; grew;) {
                grew = false;
                for (std::size_t j = i + 1; j < sorted.size(); ++j) {
                    const Found& y = sorted[j];
                    if (merged[j] || y.x.branchA != x.x.branchA || y.x.branchB != x.x.branchB) {
                        continue;
                    }
                    // one tangent contact, reached from several boxes
                    const bool sameContact = x.x.kind == LC_ParametricIntersection::Kind::Tangent &&
                                             y.x.kind == LC_ParametricIntersection::Kind::Tangent &&
                                             x.reachBranch == y.reachBranch && x.reachLo <= y.reachHi &&
                                             y.reachLo <= x.reachHi;
                    const bool samePoint =
                        y.x.point.distanceTo(x.x.point) <= m_options.tolerance && sameOccurrence(x.x, y.x);
                    if (!sameContact && !samePoint) {
                        continue;
                    }
                    merged[j] = true;
                    grew = true;
                    const LC_ParametricIntersection::Kind kind =
                        rank(y.x.kind) > rank(x.x.kind) ? y.x.kind : x.x.kind;
                    if (sameContact) {
                        // the nearest approach stands for the contact
                        if (y.distance < x.distance) {
                            x.x = y.x;
                            x.distance = y.distance;
                        }
                        x.reachLo = std::min(x.reachLo, y.reachLo);
                        x.reachHi = std::max(x.reachHi, y.reachHi);
                    }
                    x.x.kind = kind;
                }
            }
            result.push_back(x.x);
        }
        return result;
    }

    /** Whether each branch passes from one report's parameter to the other's within the tolerance. */
    bool sameOccurrence(const LC_ParametricIntersection& x, const LC_ParametricIntersection& y) const {
        const auto close = [this](const std::size_t branch, const double s, const double t) {
            if (s == t) {
                return true;
            }
            // the branch between the two parameters stays within the tolerance of both
            const double lo = std::min(s, t);
            const double hi = std::max(s, t);
            for (std::size_t k = 0; k < m_segments.size(); ++k) {
                const LC_ParametricSegment& seg = m_segments[k];
                if (seg.branch != branch || hi < seg.t0 || lo > seg.t1) {
                    continue;
                }
                Bounds b;
                if (!bound(k, std::max(lo, seg.t0), std::min(hi, seg.t1), b) ||
                    std::hypot(b.x.width(), b.y.width()) > 2.0 * m_options.tolerance) {
                    return false;
                }
            }
            return true;
        };
        return close(x.branchA, x.parameterA, y.parameterA) && close(x.branchB, x.parameterB, y.parameterB);
    }

    const LC_ParametricCurves& m_curves;
    const LC_IntersectionOptions& m_options;
    const std::vector<LC_ParametricSegment>& m_segments;
    std::vector<Leaf> m_leaves;
    std::vector<std::size_t> m_branchLeaves;
    std::vector<Join> m_joins;
    struct Corner {
        std::size_t before;
        std::size_t after;
        RS_Vector point;
    };
    std::vector<Corner> m_corners;
    struct Found {
        LC_ParametricIntersection x;
        std::size_t reachBranch;
        double reachLo;
        double reachHi;
        double distance;
    };
    std::vector<Found> m_found;
    LC_IntersectionWorkStats m_work;
    bool m_hasFailureDomain{false};
    LC_IntersectionDomain m_failureDomain{};
    unsigned m_failureDepth{0};
};

} // namespace

LC_IntersectionResult findIntersections(const LC_ParametricCurves& curves, const LC_IntersectionOptions& options) {
    return options.strict ? findStrictIntersections(curves, options) : Solver{curves, options}.run();
}
