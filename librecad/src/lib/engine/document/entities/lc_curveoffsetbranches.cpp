/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Side selection, offset jets, joins and the Direct branches of one source.

#include "lc_curveoffsetengine.h"
#include "lc_curveoffsetinternal.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <memory>
#include <tuple>
#include <utility>
#include "lc_curvejet.h"
#include "lc_offsetsource.h"

namespace LC_CurveOffsetInternal {

// ---------------------------------------------------------------------------
// Side selection (plan 5.3)
// ---------------------------------------------------------------------------
struct NearestCandidate {
    double t;
    double distance;
};

/** Safeguarded Newton on g(t) = (C(t) - P) . C'(t) inside [lo, hi]. */
double refineNearest(const OffsetSource& source, const RS_Vector& p, double t, double lo, double hi,
                     const double parameterTolerance) {
    for (int iteration = 0; iteration < 60; ++iteration) {
        LC_CurveJet jet;
        if (!source.jet(t, LC_CurveEvaluationSide::Interior, jet)) {
            break;
        }
        const RS_Vector r = jet.point - p;
        const double g = dot(r, jet.first);
        const double gp = dot(jet.first, jet.first) + dot(r, jet.second);
        // keep the bracket around the minimum: g < 0 before it, g > 0 after it
        if (g < 0.0) {
            lo = t;
        }
        else if (g > 0.0) {
            hi = t;
        }
        else {
            return t;
        }
        double next = (gp > 0.0) ? t - g / gp : std::numeric_limits<double>::quiet_NaN();
        if (!(next > lo && next < hi)) {
            next = lo + 0.5 * (hi - lo);
        }
        if (std::abs(next - t) <= parameterTolerance) {
            return next;
        }
        t = next;
    }
    return t;
}

LC_OffsetSideResolution resolveSideImpl(const OffsetSource& source, const RS_Vector& p,
                                        const LC_CurveOffsetTolerances& tolerance) {
    LC_OffsetSideResolution result;
    result.status = LC_CurveOffsetStatus::AmbiguousSide;
    const std::vector<double>& breaks = source.breaks();
    if (breaks.size() < 2 || !isFinite(p)) {
        result.status = LC_CurveOffsetStatus::InvalidSource;
        return result;
    }

    // Seed every span at its ends and interior samples, keep the local minima of
    // the distance, and refine each one.
    constexpr int samplesPerSpan = 32;
    std::vector<double> ts;
    std::vector<double> ds;
    for (size_t i = 0; i + 1 < breaks.size(); ++i) {
        for (int k = 0; k < samplesPerSpan; ++k) {
            ts.push_back(breaks[i] + (breaks[i + 1] - breaks[i]) * k / samplesPerSpan);
        }
    }
    ts.push_back(breaks.back());
    for (const double t : ts) {
        LC_CurveJet jet;
        if (!source.jet(t, LC_CurveEvaluationSide::Interior, jet)) {
            result.status = LC_CurveOffsetStatus::InvalidSource;
            return result;
        }
        ds.push_back(jet.point.distanceTo(p));
    }

    const bool closed = source.closed();
    const size_t n = ts.size();
    std::vector<NearestCandidate> candidates;
    for (size_t k = 0; k < n; ++k) {
        // A closed curve's first and last samples are the same point, the seam:
        // its neighbours wrap, and it is refined on both sides, after the seam
        // from the first sample and before it from the last.
        const bool first = (k == 0);
        const bool last = (k + 1 == n);
        const double before = first ? (closed ? ds[n - 2] : RS_MAXDOUBLE) : ds[k - 1];
        const double after = last ? (closed ? ds[1] : RS_MAXDOUBLE) : ds[k + 1];
        if (ds[k] > before || ds[k] > after) {
            continue;
        }
        const double lo = first ? ts.front() : ts[k - 1];
        const double hi = last ? ts.back() : ts[k + 1];
        const double t = refineNearest(source, p, ts[k], lo, hi, tolerance.parameter);
        // Refined from one side, a closed seam stops exactly at the seam when the
        // minimum lies across it, which the other side's refinement finds; a seam
        // point that is no minimum can carry the tangent of a sharp turn there.
        if (closed && (first || last) && t == (first ? ts.front() : ts.back())) {
            LC_CurveJet across;
            if (source.jet(first ? ts.back() : ts.front(), LC_CurveEvaluationSide::Interior, across)) {
                const double g = dot(across.point - p, across.first);
                if (first ? g > 0.0 : g < 0.0) {
                    continue;
                }
            }
        }
        LC_CurveJet jet;
        if (source.jet(t, LC_CurveEvaluationSide::Interior, jet)) {
            candidates.push_back({t, jet.point.distanceTo(p)});
        }
        // a minimum at an open end need not have g = 0: keep the end itself too
        if ((first || last) && !closed) {
            candidates.push_back({ts[k], ds[k]});
        }
    }
    if (candidates.empty()) {
        return result;
    }
    double best = RS_MAXDOUBLE;
    for (const NearestCandidate& c : candidates) {
        best = std::min(best, c.distance);
    }
    if (best <= tolerance.classification) {
        return result; // the point is on the curve: no side
    }

    // Every occurrence as near as the nearest must agree on the side.
    int sign = 0;
    std::sort(candidates.begin(), candidates.end(),
              [](const NearestCandidate& a, const NearestCandidate& b) { return a.t < b.t; });
    for (const NearestCandidate& c : candidates) {
        if (c.distance - best > tolerance.classification) {
            continue;
        }
        if (!result.occurrences.empty() && std::abs(c.t - result.occurrences.back()) <= tolerance.parameter) {
            continue;
        }
        LC_CurveJet jet;
        if (!source.jet(c.t, LC_CurveEvaluationSide::Interior, jet) ||
            dot(jet.first, jet.first) <= 0.0) {
            return result;
        }
        const RS_Vector toPoint = p - jet.point;
        // Unit tangents: at a break, where the curve may turn a corner, those
        // either side of it, whose normals together point into the wedge of
        // points that have the corner as their nearest.
        RS_Vector before = jet.first / jet.first.magnitude();
        RS_Vector after = before;
        // refined towards a corner, the nearest parameter stops a hair short of it
        const auto at = std::lower_bound(breaks.begin(), breaks.end(), c.t - tolerance.parameter);
        const bool atBreak = at != breaks.end() && std::abs(*at - c.t) <= tolerance.parameter;
        const double corner = atBreak ? *at : c.t;
        if (atBreak && (closed || (corner != breaks.front() && corner != breaks.back()))) {
            LC_CurveJet l;
            LC_CurveJet r;
            const double left = (closed && corner == breaks.front()) ? breaks.back() : corner;
            const double right = (closed && corner == breaks.back()) ? breaks.front() : corner;
            if (source.jet(left, LC_CurveEvaluationSide::Left, l) && source.jet(right, LC_CurveEvaluationSide::Right, r) &&
                dot(l.first, l.first) > 0.0 && dot(r.first, r.first) > 0.0) {
                before = l.first / l.first.magnitude();
                after = r.first / r.first.magnitude();
            }
        }
        const double side = 0.5 * (cross(before, toPoint) + cross(after, toPoint));
        // the side test is as uncertain as the point's position
        if (std::abs(side) <= tolerance.classification) {
            return result;
        }
        const int s = side > 0.0 ? 1 : -1;
        if (sign != 0 && s != sign) {
            return result;
        }
        sign = s;
        result.occurrences.push_back(c.t);
    }
    if (sign == 0) {
        return result;
    }
    result.status = LC_CurveOffsetStatus::Ok;
    result.side = sign > 0 ? LC_CurveOffsetSide::Left : LC_CurveOffsetSide::Right;
    result.distance = best;
    return result;
}


// ---------------------------------------------------------------------------
// Adaptive Hermite fitting of one branch (plan 5.4, 5.6, 5.9)
// ---------------------------------------------------------------------------
/** The exact offset Q = C + d N and its derivative at t (plan 5.4). */
LC_CurveOffsetStatus computeOffsetJet(const OffsetSource& source, const double d, const double speedFloor,
                                      const double t, const LC_CurveEvaluationSide side, OffsetJet& out) {
    LC_CurveJet c;
    if (!source.jet(t, side, c)) {
        return LC_CurveOffsetStatus::InvalidSource;
    }
    const RS_Vector& v = c.first;
    const RS_Vector& a = c.second;
    const double s2 = dot(v, v);
    const double s = std::sqrt(s2);
    if (!(s > speedFloor)) {
        return LC_CurveOffsetStatus::UndefinedTangent;
    }
    // N = (-vy, vx) / s and its derivative
    const RS_Vector n{-v.y / s, v.x / s};
    const double va = dot(v, a);
    const double s3 = s * s2;
    const RS_Vector dn{-a.y / s + v.y * va / s3, a.x / s - v.x * va / s3};
    out.point = c.point + n * d;
    out.first = v + dn * d;
    out.point.z = 0.0;
    out.first.z = 0.0;
    if (!isFinite(out.point) || !isFinite(out.first)) {
        return LC_CurveOffsetStatus::FitFailed;
    }
    return LC_CurveOffsetStatus::Ok;
}

/** The Hermite cubic through a with derivative da and b with derivative db over a parameter width h. */
std::array<RS_Vector, 4> hermitePiece(const RS_Vector& a, const RS_Vector& da, const RS_Vector& b,
                                      const RS_Vector& db, const double h) {
    return {a, a + da * (h / 3.0), b - db * (h / 3.0), b};
}

/** The cubic Bezier arc of the circle about c of radius r from angle a0 to a1 (at most a quarter turn). */
std::array<RS_Vector, 4> arcPiece(const RS_Vector& c, const double r, const double a0, const double a1) {
    const double k = 4.0 / 3.0 * std::tan((a1 - a0) / 4.0) * r;
    const RS_Vector p0 = c + RS_Vector{std::cos(a0), std::sin(a0)} * r;
    const RS_Vector p3 = c + RS_Vector{std::cos(a1), std::sin(a1)} * r;
    return {p0, p0 + RS_Vector{-std::sin(a0), std::cos(a0)} * k, p3 - RS_Vector{-std::sin(a1), std::cos(a1)} * k, p3};
}



/**
 * The arc of radius |d| about a corner of the source from the offset's @p end
 * before it to its @p start after it, as pieces of at most a quarter turn; or
 * false, and no pieces, where the corner turns towards the offset, whose two
 * sides then overlap. A reversal turns away from either side.
 *
 * The pieces are close enough to the circle that offsetting the result again,
 * back by d, shrinks each of them to a stall at its corner: a coarser arc's
 * curvature swings about 1/|d|, and its offset by |d| would be a tangle, not a
 * point.
 */
bool cornerArc(const SourceJoin& join, const RS_Vector& end, const RS_Vector& start, const double d,
               const LC_CurveOffsetOptions& options, std::vector<LC_OffsetCubicPiece>& arc) {
    arc.clear();
    double turn = std::atan2(cross(join.before, join.after), dot(join.before, join.after));
    if (std::abs(std::abs(turn) - M_PI) <= options.angleTolerance) {
        turn = (d > 0.0) ? -M_PI : M_PI;
    }
    if (turn * d >= 0.0) {
        return false;
    }
    const double a0 = std::atan2(end.y - join.point.y, end.x - join.point.x);
    // A cubic arc of sweep s lies within e = 2/27 r sin^6(s/4) / cos^2(s/4) of
    // its circle, and its own offset by r within 7.45 e / s of the centre:
    // a sixteenth of what BranchBuilder::arcStall() allows.
    const auto strays = [&](const size_t pieces) {
        const double sweep = std::abs(turn) / static_cast<double>(pieces);
        const double quarter = 0.25 * sweep;
        return 8.0 * (2.0 / 27.0) * std::abs(d) * std::pow(std::sin(quarter), 6) / std::pow(std::cos(quarter), 2) /
               sweep;
    };
    constexpr size_t maxPieces = 64;
    size_t count = std::max<size_t>(1, static_cast<size_t>(std::ceil(std::abs(turn) / (0.5 * M_PI) - 1e-9)));
    while (count < maxPieces && strays(count) > options.tolerance.nodeMerge / 32.0) {
        ++count;
    }
    for (size_t k = 0; k < count; ++k) {
        const double from = a0 + turn * static_cast<double>(k) / static_cast<double>(count);
        const double to = (k + 1 == count) ? a0 + turn : a0 + turn * static_cast<double>(k + 1) / static_cast<double>(count);
        LC_OffsetCubicPiece piece;
        piece.provenance = {0, from, to, d, true};
        piece.provenance.arcCentre = join.point;
        piece.provenance.sourceCornerParameter = join.sourceParameter;
        piece.bezier = arcPiece(join.point, std::abs(d), from, to);
        if (!arc.empty()) {
            piece.bezier[0] = arc.back().bezier[3];
        }
        arc.push_back(piece);
    }
    arc.front().bezier[0] = end;
    arc.back().bezier[3] = start;
    return true;
}

class BranchBuilder {
public:
    BranchBuilder(const OffsetSource& source, const double d, const LC_CurveOffsetOptions& options,
                  const LC_OffsetSourceBudget& budget, const double speedFloor)
        : m_source{source},
          m_d{d},
          m_options{options},
          m_budget{budget},
          m_speedFloor{speedFloor} {
    }

    /**
     * The offset as branches in source order. A cusp, inside a span or at a
     * join marked in @p joinCusps (entry 0 for the seam of a closed source),
     * ends one branch and starts the next at the same point. A closed source
     * gives one closed branch without cusps; with them, the branch across its
     * seam runs from the last cusp to the first. Where the offset stalls
     * without turning back, it is not fitted: the piece after starts where the
     * piece before ends.
     */
    LC_CurveOffsetStatus build(std::vector<bool> joinCusps, const std::vector<SourceJoin>& joins,
                               std::vector<LC_OffsetBranch>& branches,
                               LC_CurveOffsetCuspIsolationDiagnostics* cuspDiagnostics = nullptr) {
        const std::vector<double>& breaks = m_source.breaks();
        std::vector<double> cusps;
        std::vector<std::pair<double, double>> stalls;
        const std::vector<bool> arcStalls = findArcStalls(joinCusps);
        // no unproved run continues across a cusp or a corner at a join
        std::vector<bool> barrier = joinCusps;
        for (size_t i = 0; i < barrier.size(); ++i) {
            barrier[i] = barrier[i] || joins[i].kind != SourceJoin::Kind::Smooth;
        }
        LC_CurveOffsetStatus status =
            isolateCusps(barrier, arcStalls, cusps, stalls, cuspDiagnostics);
        bool unclassifiedNearZeroSeam = false;
        if (m_source.closed() && breaks.size() >= 2) {
            const double start = breaks.front();
            const double end = breaks.back();
            const auto factorAndRoundoff = [&](const LC_CurveJet& jet) {
                const double speedSquared = dot(jet.first, jet.first);
                const double speed = std::sqrt(speedSquared);
                const double value = speedSquared * speed -
                                     m_d * cross(jet.first, jet.second);
                const double roundoff = 64.0 * g_eps *
                    (speedSquared * speed +
                     std::abs(m_d) * speed * jet.second.magnitude());
                return std::pair{value, roundoff};
            };
            LC_CurveJet left;
            LC_CurveJet right;
            if (m_source.jet(end, LC_CurveEvaluationSide::Left, left) &&
                m_source.jet(start, LC_CurveEvaluationSide::Right, right)) {
                const auto [leftFactor, leftRoundoff] = factorAndRoundoff(left);
                const auto [rightFactor, rightRoundoff] = factorAndRoundoff(right);
                const auto withinRoundoff = [](const double value, const double bound) {
                    return std::isfinite(value) && std::isfinite(bound) &&
                           std::abs(value) <= bound;
                };
                if (withinRoundoff(leftFactor, leftRoundoff) &&
                    withinRoundoff(rightFactor, rightRoundoff)) {
                    const double boundaryParameterTolerance = 64.0 * g_eps *
                        std::max({1.0, std::abs(start), std::abs(end)});
                    const bool candidateOwnsBoundary = std::any_of(
                        cusps.begin(), cusps.end(), [&](const double cusp) {
                            return std::abs(cusp - start) <= boundaryParameterTolerance ||
                                   std::abs(cusp - end) <= boundaryParameterTolerance;
                        });
                    const bool stallOwnsBoundary = std::any_of(
                        stalls.begin(), stalls.end(), [&](const auto& interval) {
                            return (interval.first <= start && interval.second >= start) ||
                                   (interval.first <= end && interval.second >= end);
                        });
                    unclassifiedNearZeroSeam =
                        !candidateOwnsBoundary && !stallOwnsBoundary;
                    if (cuspDiagnostics != nullptr && unclassifiedNearZeroSeam) {
                        cuspDiagnostics->unclassifiedBoundaries.push_back(
                            {start, leftFactor, rightFactor, leftRoundoff, rightRoundoff});
                    }
                }
            }
        }
        if (cuspDiagnostics != nullptr) {
            cuspDiagnostics->candidateParameters = cusps;
            cuspDiagnostics->stallIntervals = stalls;
            cuspDiagnostics->status = status;
            cuspDiagnostics->complete = status == LC_CurveOffsetStatus::Ok;
        }
        if (status != LC_CurveOffsetStatus::Ok) {
            return status;
        }
        // a cusp that fell exactly on a break acts as a join cusp there
        std::vector<bool> breakCusps = joinCusps;
        for (size_t i = 0; i < breaks.size(); ++i) {
            if (std::binary_search(cusps.begin(), cusps.end(), breaks[i])) {
                breakCusps[(i + 1 == breaks.size()) ? 0 : i] = true;
            }
        }
        // Do not wrap the first and last branches into one orientation sample
        // when the seam is numerically near a cusp but no isolated event owns
        // it. joinCorners() merges the boundary only when the adjacent branch
        // orientation classifications agree.
        if (unclassifiedNearZeroSeam) {
            breakCusps[0] = true;
        }
        branches.assign(1, LC_OffsetBranch{});
        // A single restricted region fragment may split again at interior cusps.
        const auto branchLimit = m_options.mode == LC_CurveOffsetMode::RegionBoundary
                                   ? m_options.maxArrangementEdges : std::numeric_limits<size_t>::max();
        // what lies between each branch and the next: a cusp, or the join at a break
        std::vector<size_t> after; // a join index, or npos for a cusp
        constexpr size_t cusp = std::numeric_limits<size_t>::max();
        auto next = cusps.begin();
        auto stall = stalls.begin();
        double resume = breaks.front(); // where fitting continues after a stall, which may cross a join
        for (size_t span = 0; span + 1 < breaks.size(); ++span) {
            const double a = breaks[span];
            const double b = breaks[span + 1];
            if (span > 0 && (breakCusps[span] || joins[span].kind != SourceJoin::Kind::Smooth)) {
                if (branches.size() >= branchLimit) return LC_CurveOffsetStatus::LimitExceeded;
                after.push_back(joins[span].kind != SourceJoin::Kind::Smooth ? span : cusp);
                branches.emplace_back();
            }
            double from = std::max(a, resume);
            while (true) {
                const bool cuspHere = next != cusps.end() && *next < b;
                const bool stallHere = stall != stalls.end() && stall->first < b;
                if (!cuspHere && !stallHere) {
                    break;
                }
                if (cuspHere && (!stallHere || *next <= stall->first)) {
                    if (*next > from) {
                        status = fitSpan(span, from, *next, branches.back());
                        if (status != LC_CurveOffsetStatus::Ok) {
                            return status;
                        }
                        if (branches.size() >= branchLimit) return LC_CurveOffsetStatus::LimitExceeded;
                        after.push_back(cusp);
                        branches.emplace_back();
                        from = *next;
                    }
                    ++next;
                    continue;
                }
                if (stall->first > from) {
                    status = fitSpan(span, from, stall->first, branches.back());
                    if (status != LC_CurveOffsetStatus::Ok) {
                        return status;
                    }
                }
                resume = stall->second;
                from = std::max(from, resume);
                ++stall;
            }
            if (from < b) {
                status = fitSpan(span, from, b, branches.back());
                if (status != LC_CurveOffsetStatus::Ok) {
                    return status;
                }
            }
        }
        for (size_t i = 0; i < branches.size(); ++i) {
            if (branches[i].cubicPieces.empty()) {
                const bool noOffsetGeometry =
                    std::all_of(branches.begin(), branches.end(), [](const LC_OffsetBranch& branch) {
                        return branch.cubicPieces.empty();
                    });
                return noOffsetGeometry ? LC_CurveOffsetStatus::SingularOffset
                                        : LC_CurveOffsetStatus::AmbiguousTopology;
            }
            if (i > 0 && after[i - 1] == cusp) {
                // branches meet at their cusp exactly; across a join its two
                // evaluations differ by rounding
                const RS_Vector& end = branches[i - 1].cubicPieces.back().bezier[3];
                RS_Vector& start = branches[i].cubicPieces.front().bezier[0];
                if (start.distanceTo(end) > m_options.tolerance.nodeMerge) {
                    return LC_CurveOffsetStatus::DiscontinuousNormal;
                }
                start = end;
            }
        }
        if (m_source.closed()) {
            if (joins[0].kind != SourceJoin::Kind::Smooth) {
                after.push_back(0); // a corner at the seam
            }
            else {
                auto& last = branches.back().cubicPieces.back().bezier[3];
                const RS_Vector& first = branches.front().cubicPieces.front().bezier[0];
                if (last.distanceTo(first) > m_options.tolerance.nodeMerge) {
                    return LC_CurveOffsetStatus::DiscontinuousNormal;
                }
                last = first;
                if (breakCusps[0]) {
                    after.push_back(cusp);
                }
                else if (branches.size() == 1) {
                    branches.front().closed = true;
                }
                else {
                    // the last branch continues across the seam into the first
                    std::vector<LC_OffsetCubicPiece>& wrapped = branches.back().cubicPieces;
                    wrapped.insert(wrapped.end(), branches.front().cubicPieces.begin(),
                                   branches.front().cubicPieces.end());
                    branches.front().cubicPieces = std::move(wrapped);
                    branches.pop_back();
                }
            }
        }
        // 1 - d kappa keeps its sign between cusps: its widest piece decides,
        // away from the cusps and stalls where it is all but zero
        for (LC_OffsetBranch& branch : branches) {
            const LC_OffsetBranchProvenance& middle =
                std::max_element(branch.cubicPieces.begin(), branch.cubicPieces.end(),
                                 [](const LC_OffsetCubicPiece& l, const LC_OffsetCubicPiece& r) {
                                     return l.provenance.sourceT1 - l.provenance.sourceT0 <
                                            r.provenance.sourceT1 - r.provenance.sourceT0;
                                 })
                    ->provenance;
            const double g =
                factorNumeratorAt(0.5 * (middle.sourceT0 + middle.sourceT1), LC_CurveEvaluationSide::Interior);
            if (!std::isfinite(g) || g == 0.0) {
                return LC_CurveOffsetStatus::AmbiguousRegularity;
            }
            branch.reversed = g < 0.0;
        }
        std::vector<Link> links;
        for (const size_t join : after) {
            links.push_back(join == cusp ? Link{Link::Kind::Cusp, nullptr} : Link{Link::Kind::Join, &joins[join]});
        }
        joinCorners(branches, links);
        // trimming first cuts every swallowtail it can where its neighbours cross
        if (m_options.mode != LC_CurveOffsetMode::Trimmed) {
            LC_CurveOffset::collapseTinyReversals(
                branches, m_options.tolerance.nodeMerge,
                cuspDiagnostics == nullptr ? nullptr : &cuspDiagnostics->collapsedTinyReversals);
        }
        return LC_CurveOffsetStatus::Ok;
    }

    double maxObservedError() const {
        return m_maxError;
    }

    std::size_t samples() const {
        return m_samples;
    }

private:
    struct Leaf {
        double t0;
        double t1;
        unsigned depth;
    };

    /** What lies between a branch and the next: a cusp, or a join of the source. */
    struct Link {
        enum class Kind {
            Cusp,
            Join,
            /** Resolved: consecutive parts that run on as one branch. */
            Through,
            /** Resolved: the overlapping ends of a corner that turns towards the offset. */
            Overlap
        };
        Kind kind;
        const SourceJoin* join;
    };

    /**
     * Resolves the joins between consecutive branches (@p links[i] follows
     * branch i; one more than the branches' gaps for a closed source, the last
     * from the last branch to the first) and sets how each branch ends. A snap
     * closes at its middle; a corner that turns away from the offset gets an
     * arc of radius |d| about it; one that turns towards it leaves its two
     * sides overlapping. Parts that run on in the same direction become one
     * branch: an arc never joins a reversed branch, which turns back into it.
     */
    void joinCorners(std::vector<LC_OffsetBranch>& branches, std::vector<Link>& links) const {
        const bool cyclic = links.size() == branches.size();
        std::vector<LC_OffsetBranch> parts;
        parts.reserve(branches.size() + links.size()); // at most one corner arc per link
        std::vector<Link::Kind> between; // resolved links, between[i] after parts[i]
        const auto through = [](const bool a, const bool b) {
            return a == b ? Link::Kind::Through : Link::Kind::Cusp;
        };
        for (size_t i = 0; i < branches.size(); ++i) {
            parts.push_back(branches[i]);
            if (i >= links.size()) {
                break;
            }
            const Link& link = links[i];
            // a closed source's last link runs into the first branch, already a part
            LC_OffsetBranch& nextBranch = (i + 1 < branches.size()) ? branches[i + 1] : parts.front();
            // read before any push_back: on the last link of a closed source
            // nextBranch is an element of parts, which a push can move
            const bool nextReversed = nextBranch.reversed;
            if (link.kind == Link::Kind::Cusp) {
                // the offset turns back at a cusp: one between two branches running
                // the same way was rounding, and they run on as one
                between.push_back(through(parts.back().reversed, nextReversed));
                continue;
            }
            const SourceJoin& join = *link.join;
            RS_Vector& end = parts.back().cubicPieces.back().bezier[3];
            RS_Vector& start = nextBranch.cubicPieces.front().bezier[0];
            if (join.kind == SourceJoin::Kind::Snap) {
                const RS_Vector middle = (end + start) * 0.5;
                end = middle;
                start = middle;
                between.push_back(through(parts.back().reversed, nextReversed));
                continue;
            }
            LC_OffsetBranch arc;
            if (!cornerArc(join, end, start, m_d, m_options, arc.cubicPieces)) {
                between.push_back(Link::Kind::Overlap);
                continue;
            }
            between.push_back(through(parts.back().reversed, false));
            parts.push_back(std::move(arc));
            between.push_back(through(false, nextReversed));
        }
        if (cyclic && !parts.empty() && std::all_of(between.begin(), between.end(),
                                                    [](const Link::Kind k) { return k == Link::Kind::Through; })) {
            LC_OffsetBranch ring;
            ring.reversed = parts.front().reversed;
            for (LC_OffsetBranch& part : parts) {
                ring.cubicPieces.insert(ring.cubicPieces.end(), part.cubicPieces.begin(), part.cubicPieces.end());
            }
            ring.closed = true;
            branches.assign(1, std::move(ring));
            return;
        }
        // start after a link that parts do not run on through
        const size_t n = parts.size();
        size_t first = 0;
        if (cyclic) {
            while (between[(first + n - 1) % n] == Link::Kind::Through) {
                ++first;
            }
        }
        const auto endOf = [](const Link::Kind k) {
            return k == Link::Kind::Cusp ? LC_OffsetBranchEnd::Cusp : LC_OffsetBranchEnd::Kink;
        };
        branches.clear();
        for (size_t step = 0; step < n; ++step) {
            const size_t i = (first + step) % n;
            const bool continues = step > 0 && between[(i + n - 1) % n] == Link::Kind::Through;
            if (!continues) {
                branches.push_back(std::move(parts[i]));
                LC_OffsetBranch& b = branches.back();
                b.startEnd = (step == 0 && !cyclic) ? LC_OffsetBranchEnd::Free : endOf(between[(i + n - 1) % n]);
            }
            else {
                std::vector<LC_OffsetCubicPiece>& pieces = branches.back().cubicPieces;
                pieces.insert(pieces.end(), parts[i].cubicPieces.begin(), parts[i].cubicPieces.end());
            }
            const bool last = step + 1 == n;
            branches.back().endEnd = (last && !cyclic) ? LC_OffsetBranchEnd::Free : endOf(between[i]);
        }
    }

    LC_CurveOffsetStatus offsetJet(const double t, const LC_CurveEvaluationSide side, OffsetJet& out) {
        if (++m_samples > m_options.maxSamples) {
            return LC_CurveOffsetStatus::LimitExceeded;
        }
        return computeOffsetJet(m_source, m_d, m_speedFloor, t, side, out);
    }

    /**
     * |C'|^3 - d (C' x C'') at t, which has the sign of 1 - d kappa where the
     * tangent exists and, unlike it, stays continuous where it does not.
     * NaN on failure.
     */
    double factorNumeratorAt(const double t, const LC_CurveEvaluationSide side) const {
        LC_CurveJet c;
        if (!m_source.jet(t, side, c)) {
            return std::numeric_limits<double>::quiet_NaN();
        }
        const double s2 = dot(c.first, c.first);
        return s2 * std::sqrt(s2) - m_d * cross(c.first, c.second);
    }

    /** A certified sign of the offset factor on a nonempty parameter interval. */
    bool factorNumeratorSignBounded(const double a, const double b, int& sign) const {
        LC_CurveJetBounds bounds;
        if (!(a < b) || !m_source.boundJetWithProducts(a, b, bounds) ||
            !bounds.speedSquared().isPositive()) {
            return false;
        }
        const LC_Interval factor = bounds.offsetFactorNumerator(m_d);
        if (factor.lo() > 0.0) {
            sign = 1;
            return true;
        }
        if (factor.hi() < 0.0) {
            sign = -1;
            return true;
        }
        return false;
    }

    double speedAt(const double t, const LC_CurveEvaluationSide side) const {
        LC_CurveJet c;
        return m_source.jet(t, side, c) ? c.first.magnitude() : 0.0;
    }

    /**
     * True if the offset stalls over the whole span [a, b] because the span is
     * a circular arc of radius |d| on the offset's side, within a distance that
     * keeps its offset within half the merge tolerance of the arc's centre.
     * Proving that box by box would take millions of boxes: 1 - d kappa is all
     * but zero throughout. Instead the span's cubic net, from the jets at its
     * ends, is compared with the cubic that approximates the arc. Their nets
     * eta apart bound the points eta apart and the tangents 6 eta / h apart,
     * against an arc tangent of at least 0.97 r |sweep| / h; the approximating
     * cubic's own offset strays from the centre by 7.45 e / |sweep| at most
     * (measured for sweeps up to a quarter turn; 8 is used), where e is its
     * distance from the circle.
     */
    bool arcStall(const double a, const double b) const {
        if (!m_source.cubicSpans()) {
            return false;
        }
        LC_CurveJet start;
        LC_CurveJet end;
        if (!m_source.jet(a, LC_CurveEvaluationSide::Right, start) ||
            !m_source.jet(b, LC_CurveEvaluationSide::Left, end)) {
            return false;
        }
        const double startSpeed = start.first.magnitude();
        const double endSpeed = end.first.magnitude();
        if (!(startSpeed > m_speedFloor) || !(endSpeed > m_speedFloor)) {
            return false;
        }
        const double merge = m_options.tolerance.nodeMerge;
        const RS_Vector c0 = start.point + RS_Vector{-start.first.y, start.first.x} * (m_d / startSpeed);
        const RS_Vector c1 = end.point + RS_Vector{-end.first.y, end.first.x} * (m_d / endSpeed);
        if (!(c0.distanceTo(c1) <= 0.25 * merge)) {
            return false;
        }
        const RS_Vector centre = (c0 + c1) * 0.5;
        const double r = std::abs(m_d);
        const double a0 = std::atan2(start.point.y - centre.y, start.point.x - centre.x);
        // around the centre the way the curve turns: anticlockwise for an offset to the left
        double sweep = std::remainder(std::atan2(end.point.y - centre.y, end.point.x - centre.x) - a0, 2.0 * M_PI);
        if ((m_d > 0.0) != (sweep > 0.0) || std::abs(sweep) > 0.5 * M_PI) {
            return false;
        }
        const double h = b - a;
        const std::array<RS_Vector, 4> net{start.point, start.point + start.first * (h / 3.0),
                                           end.point - end.first * (h / 3.0), end.point};
        const std::array<RS_Vector, 4> ideal = arcPiece(centre, r, a0, a0 + sweep);
        double eta = 0.0;
        for (size_t k = 0; k < net.size(); ++k) {
            eta = std::max(eta, net[k].distanceTo(ideal[k]));
        }
        const double slowest = 0.97 * r * std::abs(sweep);
        if (!(6.0 * eta < slowest)) {
            return false;
        }
        const double normals = 0.5 * M_PI * 6.0 * eta / slowest; // the largest angle between them
        const double quarter = 0.25 * std::abs(sweep);
        const double own = 8.0 * (2.0 / 27.0) * r * std::pow(std::sin(quarter), 6) / std::pow(std::cos(quarter), 2) /
                           std::abs(sweep);
        return eta + r * normals + own <= 0.5 * merge;
    }

    /**
     * The spans over which the offset stalls on an arc (arcStall()), by span
     * index. The join cusps inside a run of them are dropped: the offset turns
     * back within it, if at all, by what the signs of 1 - d kappa on either
     * side say, and then at the run's start. A run at the seam of a closed
     * source, or one that is all of it, is left to the boxes.
     */
    std::vector<bool> findArcStalls(std::vector<bool>& joinCusps) const {
        const std::vector<double>& breaks = m_source.breaks();
        const size_t spans = breaks.size() - 1;
        std::vector<bool> stalled(spans, false);
        for (size_t span = 0; span < spans; ++span) {
            stalled[span] = arcStall(breaks[span], breaks[span + 1]);
        }
        for (size_t first = 0; first < spans;) {
            if (!stalled[first]) {
                ++first;
                continue;
            }
            size_t last = first;
            while (last + 1 < spans && stalled[last + 1]) {
                ++last;
            }
            const bool atSeam = m_source.closed() && (first == 0 || last + 1 == spans);
            if (atSeam || (first == 0 && last + 1 == spans)) {
                std::fill(stalled.begin() + static_cast<std::ptrdiff_t>(first),
                          stalled.begin() + static_cast<std::ptrdiff_t>(last + 1), false);
                first = last + 1;
                continue;
            }
            for (size_t join = first + 1; join <= last; ++join) {
                joinCusps[join] = false;
            }
            bool turnsBack = false;
            if (first > 0 && last + 1 < spans) {
                const double before = factorNumeratorAt(breaks[first], LC_CurveEvaluationSide::Left);
                const double after = factorNumeratorAt(breaks[last + 1], LC_CurveEvaluationSide::Right);
                turnsBack = std::isfinite(before) && std::isfinite(after) && before != 0.0 && after != 0.0 &&
                            std::signbit(before) != std::signbit(after);
            }
            if (first > 0) {
                joinCusps[first] = turnsBack;
            }
            if (last + 1 < spans) {
                joinCusps[last + 1] = false;
            }
            first = last + 1;
        }
        return stalled;
    }

    /** Boxes too small to split in which regularity could not be proved, consecutive in parameter. */
    struct Run {
        double t0;
        double t1;
        /** A bound on how far the offset moves over the run. */
        double extent;
        unsigned boxes;
        /** The span of the run's last box, and that box, for a failure report. */
        size_t span;
        Leaf last;
        int rationalRootVariationUpperBound{0};
        bool rationalRootVariationBounded{true};
        int rationalRootIntervalVariationUpperBound{0};
        bool rationalRootIntervalVariationBounded{true};
    };

    /**
     * The cusps of the offset away from the joins, in source order, and the
     * stalls: parameter intervals over which the offset moves less than the
     * merge tolerance and does not turn back. Every span is proved box by box
     * to have a nonvanishing tangent and 1 - d kappa away from zero, except for
     * runs of boxes too small to split. A run continues across a join where
     * 1 - d kappa keeps its sign, and across the seam of a closed source, since
     * a root next to either leaves unproved boxes on both sides. Over a run
     * the offset must move less than the fit tolerance; each sign change of
     * 1 - d kappa found by sampling the run is a cusp, found by bisection. A
     * run with no sign change, or an even number of them, is a stall if the
     * offset moves less than the merge tolerance over it: 1 - d kappa touches
     * zero there (the distance equals a radius of curvature), or two cusps lie
     * closer than the tolerance. Any other run is a singularity: a vanishing
     * tangent, or roots the samples cannot tell apart. The spans marked in
     * @p arcStalls are stalls as they are.
     */
    LC_CurveOffsetStatus isolateCusps(
        const std::vector<bool>& joinCusps, const std::vector<bool>& arcStalls,
        std::vector<double>& cusps, std::vector<std::pair<double, double>>& stalls,
        LC_CurveOffsetCuspIsolationDiagnostics* cuspDiagnostics) {
        // Interval bounds of 1 - d kappa widen with the box, so near a double
        // root, where the distance equals a radius of curvature, the unproved
        // run grows like the inverse square root of the finest box: about a
        // thousand boxes at the default depth, depending on the curve's
        // orientation. The cap only stops a span that is unproved throughout.
        constexpr unsigned maxRunBoxes = 16384;
        constexpr size_t maxIsolationBoxes = 262144;
        constexpr unsigned maxCuspDepth = 48;
        const unsigned subdivisionDepth =
            m_source.rationalCuspRootBounds()
                ? (m_options.maxSubdivisionDepth > maxCuspDepth - 28
                       ? maxCuspDepth
                       : m_options.maxSubdivisionDepth + 28)
                : m_options.maxSubdivisionDepth;
        const std::vector<double>& breaks = m_source.breaks();
        std::vector<Run> runs;
        size_t visitedBoxes = 0;
        const auto failAt = [&](const LC_CurveOffsetStatus status, const size_t span,
                                const double t0, const double t1,
                                const LC_CurveOffsetCuspFailureStage stage) {
            if (cuspDiagnostics != nullptr) {
                cuspDiagnostics->failureSpan = span;
                cuspDiagnostics->failureT0 = t0;
                cuspDiagnostics->failureT1 = t1;
                cuspDiagnostics->failureStage = stage;
            }
            return status;
        };
        for (size_t span = 0; span + 1 < breaks.size(); ++span) {
            const double a = breaks[span];
            const double b = breaks[span + 1];
            if (cuspDiagnostics != nullptr && a < b)
                ++cuspDiagnostics->spansVisited;
            if (arcStalls[span]) {
                stalls.emplace_back(a, b);
                continue;
            }
            std::vector<Leaf> stack{{a, b, 0}};
            while (!stack.empty()) {
                const Leaf leaf = stack.back();
                stack.pop_back();
                if (++visitedBoxes > maxIsolationBoxes) {
                    if (cuspDiagnostics != nullptr) {
                        cuspDiagnostics->isolationBoxesVisited = visitedBoxes;
                        if (!runs.empty() && runs.back().span == span) {
                            cuspDiagnostics->failingRunBoxes = runs.back().boxes;
                            cuspDiagnostics->failingRunExtent = runs.back().extent;
                            cuspDiagnostics->failingRunObserved = true;
                        }
                    }
                    return failAt(LC_CurveOffsetStatus::AmbiguousRegularity, span,
                                  leaf.t0, leaf.t1,
                                  LC_CurveOffsetCuspFailureStage::IsolationWorkLimit);
                }
                if (cuspDiagnostics != nullptr) {
                    cuspDiagnostics->isolationBoxesVisited = visitedBoxes;
                }
                LC_CurveJetBounds bounds;
                // Product bounds are only used to classify source/offset
                // regularity. Keep the ordinary component bounds for later
                // fitting and intersection work, where their narrower boxes
                // produce more useful subdivisions.
                const bool bounded = m_source.boundJetForCusp(leaf.t0, leaf.t1, m_d, bounds);
                const bool speedProved = bounded && bounds.speedSquared().isPositive();
                const LC_Interval g = bounded ? bounds.offsetFactorNumerator(m_d) : LC_Interval{};
                if (speedProved && g.excludesZero()) {
                    continue;
                }
                if (speedProved && bounds.rationalCuspNoRootCertified) {
                    continue;
                }
                if (speedProved && bounds.rationalCuspRootVariationUpperBound == 1) {
                    const double next = std::nextafter(leaf.t0, leaf.t1);
                    const double previous = std::nextafter(leaf.t1, leaf.t0);
                    int sign0 = 0;
                    int sign1 = 0;
                    if (factorNumeratorSignBounded(leaf.t0, next, sign0) &&
                        factorNumeratorSignBounded(previous, leaf.t1, sign1)) {
                        // Every cusp is a root of the squared rational cusp
                        // polynomial. One Bernstein sign variation bounds it
                        // by one root, so a proven sign change is the unique
                        // cusp here; equal endpoint signs rule out a tangent
                        // root too (which would have multiplicity at least 2).
                        if (sign0 != sign1) {
                            if (cusps.size() >= maxRunBoxes) {
                                return failAt(LC_CurveOffsetStatus::AmbiguousRegularity,
                                              span, leaf.t0, leaf.t1,
                                              LC_CurveOffsetCuspFailureStage::CuspCandidateLimit);
                            }
                            const LC_CurveOffsetStatus status = bisectCertifiedCusp(
                                leaf.t0, leaf.t1, sign0, sign1, cusps, cuspDiagnostics);
                            if (status != LC_CurveOffsetStatus::Ok) {
                                return failAt(status, span, leaf.t0, leaf.t1,
                                              LC_CurveOffsetCuspFailureStage::CuspBisection);
                            }
                        }
                        continue;
                    }
                }
                // If g' has one strict sign on this box, endpoint signs prove
                // its complete root count: zero roots when they agree, one
                // simple root when they differ. This removes sampling from
                // the easy part of cusp isolation without treating a possible
                // tangency (where g' contains zero) as a cusp.
                const LC_Interval dg = speedProved ? bounds.offsetFactorDerivativeSignNumerator(m_d)
                                                   : LC_Interval{};
                if (speedProved && dg.isValid() && dg.excludesZero()) {
                    const double next = std::nextafter(leaf.t0, leaf.t1);
                    const double previous = std::nextafter(leaf.t1, leaf.t0);
                    int sign0 = 0;
                    int sign1 = 0;
                    const bool sign0Proved = factorNumeratorSignBounded(leaf.t0, next, sign0);
                    const bool sign1Proved = factorNumeratorSignBounded(previous, leaf.t1, sign1);
                    if (sign0Proved && sign1Proved) {
                        if (sign0 != sign1) {
                            if (cusps.size() >= maxRunBoxes) {
                                return failAt(LC_CurveOffsetStatus::AmbiguousRegularity,
                                              span, leaf.t0, leaf.t1,
                                              LC_CurveOffsetCuspFailureStage::CuspCandidateLimit);
                            }
                            const LC_CurveOffsetStatus status = bisectCertifiedCusp(
                                leaf.t0, leaf.t1, sign0, sign1, cusps, cuspDiagnostics);
                            if (status != LC_CurveOffsetStatus::Ok) {
                                return failAt(status, span, leaf.t0, leaf.t1,
                                              LC_CurveOffsetCuspFailureStage::CuspBisection);
                            }
                        }
                        continue;
                    }
                }
                const double boundedExtent =
                    speedProved && g.isValid() && bounds.speedSquared().isPositive()
                        ? std::max(std::abs(g.lo()), std::abs(g.hi())) /
                              bounds.speedSquared().lo() * (leaf.t1 - leaf.t0)
                        : std::numeric_limits<double>::infinity();
                const bool rationalRootCountUnavailable =
                    m_source.rationalCuspRootBounds() &&
                    bounds.rationalCuspRootVariationUpperBound < 0;
                const bool knotAdjacent =
                    (leaf.t0 == a && span > 0) ||
                    (leaf.t1 == b && span + 2 < breaks.size());
                // A small unresolved run touching an interior knot can hide
                // one root on each side of the knot. Refine that boundary
                // first so the two span-local root counts can become strict;
                // the normal depth and global box limits still bound this
                // work, and unresolved roots continue to fail closed.
                const bool refineKnotAdjacentRoot =
                    rationalRootCountUnavailable && knotAdjacent;
                const bool continuesUnresolvedRun =
                    !runs.empty() && runs.back().t1 == leaf.t0 &&
                    !(leaf.t0 == a && joinCusps[span]);
                const double aggregateRunExtent =
                    continuesUnresolvedRun
                        ? runs.back().extent + boundedExtent
                        : boundedExtent;
                const bool boundedSmallMotionRun =
                    speedProved &&
                    !refineKnotAdjacentRoot &&
                    (bounds.rationalCuspRootVariationUpperBound >= 2 ||
                     rationalRootCountUnavailable) &&
                    std::isfinite(boundedExtent) &&
                    std::isfinite(aggregateRunExtent) &&
                    aggregateRunExtent <= m_options.tolerance.nodeMerge;
                // A rational tangent can lose strict Bernstein coefficient
                // signs as its box narrows. Delegate only this rational
                // uncertainty, and only under the complete-motion bound; the
                // run resolver preserves refusal if its aggregate bound or
                // sampled reversal check does not justify a collapse.
                const double mid = leaf.t0 + 0.5 * (leaf.t1 - leaf.t0);
                if (!boundedSmallMotionRun && leaf.depth < subdivisionDepth &&
                    mid > leaf.t0 && mid < leaf.t1) {
                    split(stack, leaf, 0.5);
                    continue;
                }
                if (!speedProved) {
                    return failAt(irregularity(leaf, false, a, b), span,
                                  leaf.t0, leaf.t1,
                                  LC_CurveOffsetCuspFailureStage::SpeedUnproved);
                }
                // the offset moves at |Q'| = |1 - d kappa| |C'| = |g| / |C'|^2
                const LC_Interval motionFactor =
                    bounds.offsetFactorNumeratorForMotionBound(m_d);
                const double extent =
                    std::max(std::abs(motionFactor.lo()), std::abs(motionFactor.hi())) /
                    bounds.speedSquared().lo() * (leaf.t1 - leaf.t0);
                if (continuesUnresolvedRun) {
                    Run& run = runs.back();
                    run.t1 = leaf.t1;
                    run.extent += extent;
                    ++run.boxes;
                    run.span = span;
                    run.last = leaf;
                    if (run.rationalRootVariationBounded && bounds.rationalCuspRootVariationUpperBound >= 0) {
                        run.rationalRootVariationUpperBound += bounds.rationalCuspRootVariationUpperBound;
                    }
                    else {
                        run.rationalRootVariationBounded = false;
                    }
                    if (run.rationalRootIntervalVariationBounded && bounds.rationalCuspIntervalVariationUpperBound >= 0) {
                        run.rationalRootIntervalVariationUpperBound += bounds.rationalCuspIntervalVariationUpperBound;
                    }
                    else {
                        run.rationalRootIntervalVariationBounded = false;
                    }
                }
                else {
                    const bool boundedVariation = bounds.rationalCuspRootVariationUpperBound >= 0;
                    const bool boundedIntervalVariation = bounds.rationalCuspIntervalVariationUpperBound >= 0;
                    runs.push_back(Run{leaf.t0, leaf.t1, extent, 1, span, leaf,
                                       boundedVariation ? bounds.rationalCuspRootVariationUpperBound : -1, boundedVariation,
                                       boundedIntervalVariation ? bounds.rationalCuspIntervalVariationUpperBound : -1,
                                       boundedIntervalVariation});
                }
                const Run& run = runs.back();
                const bool extendsPrefixStall = run.boxes > maxRunBoxes && !stalls.empty() && stalls.back().second == run.t0 &&
                    stalls.back().first >= a && run.t1 > run.t0;
                if (run.boxes > maxRunBoxes && (run.t0 == a || extendsPrefixStall) && run.t1 > a) {
                    // A tangent/even root at the start of a knot span can
                    // leave many tiny unresolved boxes. Grow the prefix while
                    // bounding its complete offset path length, so the
                    // collapse covers the whole numerically unresolved tail
                    // instead of spending the global isolation budget one
                    // small chunk at a time.
                    const double prefixStart = extendsPrefixStall ? stalls.back().first : a;
                    const auto boundedMotion = [&](const double end, double& motion) {
                        LC_CurveJetBounds bounds;
                        if (!(prefixStart < end) ||
                            !m_source.boundJetForCusp(prefixStart, end, m_d, bounds) ||
                            !bounds.speedSquared().isPositive()) {
                            return false;
                        }
                        const LC_Interval factor =
                            bounds.offsetFactorNumeratorForMotionBound(m_d);
                        if (!factor.isValid() || !std::isfinite(factor.lo()) ||
                            !std::isfinite(factor.hi())) {
                            return false;
                        }
                        motion = std::max(std::abs(factor.lo()), std::abs(factor.hi())) /
                                 bounds.speedSquared().lo() * (end - prefixStart);
                        return std::isfinite(motion) &&
                               motion <= m_options.tolerance.nodeMerge;
                    };
                    double safeEnd = run.t1;
                    double initialMotion = 0.0;
                    if (boundedMotion(safeEnd, initialMotion)) {
                        double unsafeEnd = b;
                        double probe = safeEnd;
                        while (probe < b) {
                            const double width = safeEnd - prefixStart;
                            probe = std::min(b, prefixStart + 2.0 * width);
                            if (!(safeEnd < probe)) {
                                break;
                            }
                            double motion = 0.0;
                            if (!boundedMotion(probe, motion)) {
                                unsafeEnd = probe;
                                break;
                            }
                            safeEnd = probe;
                            if (safeEnd == b) {
                                break;
                            }
                        }
                        if (safeEnd < b && unsafeEnd > safeEnd) {
                            for (int iteration = 0; iteration < 24; ++iteration) {
                                const double mid = safeEnd + 0.5 * (unsafeEnd - safeEnd);
                                if (!(safeEnd < mid && mid < unsafeEnd)) {
                                    break;
                                }
                                double motion = 0.0;
                                if (boundedMotion(mid, motion)) {
                                    safeEnd = mid;
                                } else {
                                    unsafeEnd = mid;
                                }
                            }
                        }
                        if (run.t1 <= safeEnd) {
                            if (extendsPrefixStall) {
                                stalls.back().second = safeEnd;
                            } else {
                                stalls.emplace_back(prefixStart, safeEnd);
                            }
                            std::vector<Leaf> remaining;
                            remaining.reserve(stack.size());
                            for (const Leaf& queued : stack) {
                                if (queued.t1 <= safeEnd) {
                                    continue;
                                }
                                remaining.push_back(queued.t0 < safeEnd
                                                        ? Leaf{safeEnd, queued.t1, queued.depth + 1}
                                                        : queued);
                            }
                            stack = std::move(remaining);
                            runs.pop_back();
                            continue;
                        }
                    }
                }
                if (run.boxes > maxRunBoxes && run.t0 >= a) {
                    // A tangent/even root at a span endpoint can leave a large
                    // unproved cluster even though the offset's entire tail is
                    // smaller than one merge tolerance. Bound that tail as a
                    // whole before collapsing it; this avoids both an
                    // unbounded subdivision increase and a guessed root count.
                    LC_CurveJetBounds tailBounds;
                    if (m_source.boundJetForCusp(run.t0, b, m_d, tailBounds) &&
                        tailBounds.speedSquared().isPositive()) {
                        const LC_Interval tailFactor =
                            tailBounds.offsetFactorNumeratorForMotionBound(m_d);
                        if (tailFactor.isValid() && std::isfinite(tailFactor.lo()) &&
                            std::isfinite(tailFactor.hi())) {
                            const double tailExtent =
                                std::max(std::abs(tailFactor.lo()), std::abs(tailFactor.hi())) /
                                tailBounds.speedSquared().lo() * (b - run.t0);
                            if (std::isfinite(tailExtent) &&
                                tailExtent <= m_options.tolerance.nodeMerge) {
                                stalls.emplace_back(run.t0, b);
                                runs.pop_back();
                                stack.clear();
                                break;
                            }
                        }
                    }
                }
                if (run.boxes > maxRunBoxes || !(run.extent <= m_options.tolerance.fit)) {
                    if (cuspDiagnostics != nullptr) {
                        cuspDiagnostics->failingRunBoxes = run.boxes;
                        cuspDiagnostics->failingRunExtent = run.extent;
                        cuspDiagnostics->failingRunObserved = true;
                    }
                    return failAt(irregularity(leaf, true, a, b), span,
                                  leaf.t0, leaf.t1,
                                  LC_CurveOffsetCuspFailureStage::UnresolvedRunBudget);
                }
            }
        }
        // A root can sit on a smooth rational knot while floating-point
        // interval bounds leave a tiny run only on one side. Bernstein's
        // variation bound limits roots of the squared cusp polynomial on
        // each piece; opposite certified signs require an odd root count.
        // A total bound of two therefore proves exactly one offset-factor
        // root across this C2 join. No sampling-only knot promotion is used.
        std::vector<std::pair<double, double>> certifiedKnotBrackets;
        if (m_source.rationalCuspRootBounds()) {
            for (size_t knotIndex = 1; knotIndex + 1 < breaks.size(); ++knotIndex) {
                const double knot = breaks[knotIndex];
                if (!m_source.smoothCuspKnot(knot)) continue;
                const double radiusLimit =
                    0.25 * std::min(knot - breaks[knotIndex - 1],
                                    breaks[knotIndex + 1] - knot);
                if (!(radiusLimit > 0.0) || !std::isfinite(radiusLimit)) continue;
                double radius = radiusLimit * 1e-6;
                for (unsigned attempt = 0; attempt < 24 && radius <= radiusLimit;
                     ++attempt, radius *= 2.0) {
                    const double lo = knot - radius;
                    const double hi = knot + radius;
                    LC_CurveJetBounds leftBounds;
                    LC_CurveJetBounds rightBounds;
                    if (!m_source.boundJetForCusp(lo, knot, m_d, leftBounds) ||
                        !m_source.boundJetForCusp(knot, hi, m_d, rightBounds) ||
                        !leftBounds.speedSquared().isPositive() ||
                        !rightBounds.speedSquared().isPositive() ||
                        leftBounds.rationalCuspIntervalVariationUpperBound < 0 ||
                        rightBounds.rationalCuspIntervalVariationUpperBound < 0 ||
                        leftBounds.rationalCuspIntervalVariationUpperBound +
                                rightBounds.rationalCuspIntervalVariationUpperBound >
                            2) {
                        continue;
                    }
                    const double afterLo = std::nextafter(lo, knot);
                    const double beforeHi = std::nextafter(hi, knot);
                    int signLo = 0;
                    int signHi = 0;
                    if (!factorNumeratorSignBounded(lo, afterLo, signLo) ||
                        !factorNumeratorSignBounded(beforeHi, hi, signHi) ||
                        signLo == signHi) {
                        continue;
                    }
                    const bool containsUnresolvedRun = std::any_of(
                        runs.begin(), runs.end(), [&](const Run& run) {
                            return lo <= run.t0 && run.t1 <= hi;
                        });
                    if (!containsUnresolvedRun) continue;
                    const bool alreadyRepresented = std::any_of(
                        cusps.begin(), cusps.end(), [&](const double cusp) {
                            return lo <= cusp && cusp <= hi;
                        });
                    if (!alreadyRepresented) {
                        if (cusps.size() >= maxRunBoxes) {
                            return failAt(LC_CurveOffsetStatus::AmbiguousRegularity,
                                          knotIndex - 1, lo, hi,
                                          LC_CurveOffsetCuspFailureStage::CuspCandidateLimit);
                        }
                        const LC_CurveOffsetStatus status =
                            bisectCertifiedCusp(lo, hi, signLo, signHi, cusps,
                                                cuspDiagnostics);
                        if (status != LC_CurveOffsetStatus::Ok) {
                            return failAt(status, knotIndex - 1, lo, hi,
                                          LC_CurveOffsetCuspFailureStage::CuspBisection);
                        }
                    }
                    certifiedKnotBrackets.emplace_back(lo, hi);
                    break;
                }
            }
        }
        // a run across the seam: from the last one, at the end, into the first
        bool wraps = false;
        if (m_source.closed() && !joinCusps[0] && runs.size() > 1 && runs.front().t0 == breaks.front() &&
            runs.back().t1 == breaks.back()) {
            wraps = true;
            if (runs.front().boxes + runs.back().boxes > maxRunBoxes ||
                !(runs.front().extent + runs.back().extent <= m_options.tolerance.fit)) {
                const Run& run = runs.back();
                return failAt(irregularity(run.last, true, breaks[run.span],
                                           breaks[run.span + 1]),
                              run.span, run.last.t0, run.last.t1,
                              LC_CurveOffsetCuspFailureStage::SeamRunBudget);
            }
        }
        for (size_t i = wraps ? 1 : 0; i < runs.size(); ++i) {
            const Run& run = runs[i];
            if (std::any_of(certifiedKnotBrackets.begin(), certifiedKnotBrackets.end(),
                            [&](const auto& bracket) {
                                return bracket.first <= run.t0 && run.t1 <= bracket.second;
                            })) {
                continue;
            }
            // a run across the seam: from the start of the last run to the end of the first
            const bool acrossSeam = wraps && i + 1 == runs.size();
            const std::vector<std::pair<double, double>> parts =
                acrossSeam ? std::vector<std::pair<double, double>>{{run.t0, breaks.back()},
                                                                    {runs.front().t0, runs.front().t1}}
                           : std::vector<std::pair<double, double>>{{run.t0, run.t1}};
            const double extent = acrossSeam ? run.extent + runs.front().extent : run.extent;
            const LC_CurveOffsetStatus status =
                resolveRun(parts, run, extent, cusps, stalls, cuspDiagnostics);
            if (status != LC_CurveOffsetStatus::Ok) {
                return failAt(status, run.span, run.last.t0, run.last.t1,
                              LC_CurveOffsetCuspFailureStage::RunResolution);
            }
        }
        // Root isolation bisects sign-changing brackets. At an exact endpoint
        // cusp, floating evaluation can put the last bracket slightly inside
        // the span and leave a tiny, unfit post-cusp branch. Snap only when a
        // derivative enclosure proves that the intervening offset motion is
        // below the fit tolerance.
        if (!m_source.closed()) {
            for (double& cusp : cusps) {
                double nearestBreak = cusp;
                double nearestGap = std::numeric_limits<double>::infinity();
                for (const double boundary : breaks) {
                    if (boundary != breaks.front() && boundary != breaks.back()) continue;
                    const double gap = std::abs(boundary - cusp);
                    if (gap == 0.0 || gap >= nearestGap) continue;
                    LC_CurveJet endpointJet;
                    const auto side = boundary == breaks.front() ? LC_CurveEvaluationSide::Right
                                                                  : LC_CurveEvaluationSide::Left;
                    if (!m_source.jet(boundary, side, endpointJet)) continue;
                    const double endpointSpeedSquared = dot(endpointJet.first, endpointJet.first);
                    const double endpointSpeed = std::sqrt(endpointSpeedSquared);
                    const double endpointFactor = endpointSpeedSquared * endpointSpeed -
                        m_d * cross(endpointJet.first, endpointJet.second);
                    const double endpointRoundoff = 64.0 * g_eps *
                        (endpointSpeedSquared * endpointSpeed + std::abs(m_d) * endpointSpeed *
                         endpointJet.second.magnitude());
                    if (!std::isfinite(endpointFactor) || !std::isfinite(endpointRoundoff) ||
                        std::abs(endpointFactor) > endpointRoundoff) {
                        continue;
                    }
                    const double lo = std::min(boundary, cusp);
                    const double hi = std::max(boundary, cusp);
                    const auto upper = std::upper_bound(breaks.begin(), breaks.end(), lo);
                    if (upper == breaks.begin() || upper == breaks.end()) continue;
                    const std::size_t span = static_cast<std::size_t>(upper - breaks.begin() - 1);
                    if (hi > breaks[span + 1]) continue;
                    LC_CurveJetBounds bounds;
                    if (!m_source.boundJetForCusp(lo, hi, m_d, bounds) ||
                        !bounds.speedSquared().isPositive()) {
                        continue;
                    }
                    const LC_Interval factor = bounds.offsetFactorNumerator(m_d);
                    if (!factor.isValid()) continue;
                    const double motionBound =
                        std::max(std::abs(factor.lo()), std::abs(factor.hi())) /
                        bounds.speedSquared().lo() * gap;
                    if (std::isfinite(motionBound) && motionBound <= m_options.tolerance.fit) {
                        nearestBreak = boundary;
                        nearestGap = gap;
                    }
                }
                cusp = nearestBreak;
            }
        }
        std::sort(cusps.begin(), cusps.end());
        cusps.erase(std::unique(cusps.begin(), cusps.end()), cusps.end());
        std::sort(stalls.begin(), stalls.end());
        return LC_CurveOffsetStatus::Ok;
    }

    /**
     * The cusps in a run, given as one interval or, across a closed source's
     * seam, as two, from samples of 1 - d kappa at a few points per box; or the
     * run as a stall, if the samples change sign an even number of times and
     * the offset moves less than the merge tolerance over it (@p extent bounds
     * that motion).
     */
    LC_CurveOffsetStatus resolveRun(const std::vector<std::pair<double, double>>& parts, const Run& run,
                                    const double extent, std::vector<double>& cusps,
                                    std::vector<std::pair<double, double>>& stalls,
                                    LC_CurveOffsetCuspIsolationDiagnostics* cuspDiagnostics) {
        const std::vector<double>& breaks = m_source.breaks();
        const int count = static_cast<int>(std::min(256u, 4u * run.boxes + 4u));
        std::vector<double> found;
        std::vector<double> exactRoots;
        std::vector<std::pair<double, double>> signBrackets;
        std::size_t changes = 0;
        int firstRunSign = 0;
        int lastRunSign = 0;
        const auto recordFailure = [&](const LC_CurveOffsetStatus status) {
            if (cuspDiagnostics != nullptr) {
                cuspDiagnostics->failingRunBoxes = run.boxes;
                cuspDiagnostics->failingRunSignChanges = changes;
                cuspDiagnostics->failingRunExtent = extent;
                cuspDiagnostics->failingRunObserved = true;
            }
            return status;
        };
        for (const auto& [a, b] : parts) {
            // the last sample with a nonzero value, and the first zero after it
            double lastT = a;
            double lastG = 0.0;
            double zeroT = std::numeric_limits<double>::quiet_NaN();
            for (int k = 0; k <= count; ++k) {
                const double t = (k == count) ? b : a + (b - a) * k / count;
                const LC_CurveEvaluationSide side = (k == 0)       ? LC_CurveEvaluationSide::Right
                                                    : (k == count) ? LC_CurveEvaluationSide::Left
                                                                   : LC_CurveEvaluationSide::Interior;
                const double g = factorNumeratorAt(t, side);
                if (!std::isfinite(g)) {
                    return recordFailure(LC_CurveOffsetStatus::AmbiguousRegularity);
                }
                if (g == 0.0) {
                    if (std::isnan(zeroT)) {
                        zeroT = t;
                    }
                    continue;
                }
                const int sign = std::signbit(g) ? -1 : 1;
                if (firstRunSign == 0) {
                    firstRunSign = sign;
                }
                else if (lastG == 0.0 && sign != lastRunSign) {
                    // A wrapped unresolved run is sampled as separate
                    // last-span and first-span pieces; include the transition
                    // across that seam in the same sign-change count.
                    ++changes;
                }
                lastRunSign = sign;
                if (lastG != 0.0 && std::signbit(g) != std::signbit(lastG)) {
                    ++changes;
                    if (!std::isnan(zeroT)) {
                        exactRoots.push_back(zeroT);
                    }
                    else {
                        signBrackets.emplace_back(lastT, t);
                    }
                }
                lastT = t;
                lastG = g;
                zeroT = std::numeric_limits<double>::quiet_NaN();
            }
        }
        const bool stalled = extent <= m_options.tolerance.nodeMerge;
        const bool uniqueRootCountProven =
            (run.rationalRootVariationBounded && changes == static_cast<std::size_t>(run.rationalRootVariationUpperBound)) ||
            (run.rationalRootIntervalVariationBounded && changes == static_cast<std::size_t>(run.rationalRootIntervalVariationUpperBound));
        const bool rootCountCertified = !run.rationalRootVariationBounded || uniqueRootCountProven;
        const bool boundedEvenRun = stalled && changes % 2 == 0 && firstRunSign != 0 && firstRunSign == lastRunSign;
        if (boundedEvenRun) {
            stalls.insert(stalls.end(), parts.begin(), parts.end());
            return LC_CurveOffsetStatus::Ok;
        }
        for (const double root : exactRoots) {
            found.push_back(root);
            recordCuspCandidateBox(root, root, root, LC_CurveOffsetCuspCandidateKind::ExactSample, cuspDiagnostics);
        }
        for (const auto& [lo, hi] : signBrackets) {
            const LC_CurveOffsetStatus status =
                bisectCusp(lo, hi, run, uniqueRootCountProven, found, cuspDiagnostics);
            if (status != LC_CurveOffsetStatus::Ok) {
                return recordFailure(status);
            }
        }
        // An odd count turns the offset back; an even run whose complete
        // offset path is within the merge tolerance is a swallowtail too small
        // to keep. Equal nonzero endpoint signs preserve the even-run parity
        // even when a squared-polynomial variation bound is conservative.
        if (rootCountCertified && (changes % 2 == 1 || (changes > 0 && !stalled))) {
            cusps.insert(cusps.end(), found.begin(), found.end());
            return LC_CurveOffsetStatus::Ok;
        }
        if (!stalled || (!rootCountCertified && !boundedEvenRun)) {
            if (cuspDiagnostics != nullptr) {
                cuspDiagnostics->failingRunBoxes = run.boxes;
                cuspDiagnostics->failingRunSignChanges = changes;
                cuspDiagnostics->failingRunExtent = extent;
                cuspDiagnostics->failingRunObserved = true;
            }
            return recordFailure(
                irregularity(run.last, true, breaks[run.span], breaks[run.span + 1]));
        }
        stalls.insert(stalls.end(), parts.begin(), parts.end());
        return LC_CurveOffsetStatus::Ok;
    }

    /** The root of 1 - d kappa in [lo, hi], a part of a run; it must change sign between them. */
    LC_CurveOffsetStatus bisectCusp(
        double lo, double hi, const Run& run, const bool uniqueRootProven,
        std::vector<double>& cusps,
        LC_CurveOffsetCuspIsolationDiagnostics* cuspDiagnostics) {
        const std::vector<double>& breaks = m_source.breaks();
        const double g0 = factorNumeratorAt(lo, LC_CurveEvaluationSide::Right);
        const double g1 = factorNumeratorAt(hi, LC_CurveEvaluationSide::Left);
        if (!(std::isfinite(g0) && std::isfinite(g1) && g0 != 0.0 && g1 != 0.0) ||
            std::signbit(g0) == std::signbit(g1)) {
            return irregularity(run.last, true, breaks[run.span], breaks[run.span + 1]);
        }
        const double gLo = factorNumeratorAt(lo, LC_CurveEvaluationSide::Right);
        while (true) {
            const double mid = lo + 0.5 * (hi - lo);
            if (!(mid > lo && mid < hi)) {
                break;
            }
            // the right limit is the value inside a span and exists at a break too
            const double g = factorNumeratorAt(mid, LC_CurveEvaluationSide::Right);
            if (!std::isfinite(g)) {
                return LC_CurveOffsetStatus::AmbiguousRegularity;
            }
            if (g == 0.0) {
                lo = hi = mid;
                break;
            }
            (std::signbit(g) == std::signbit(gLo) ? lo : hi) = mid;
        }
        const double root = lo + 0.5 * (hi - lo);
        cusps.push_back(root);
        recordCuspCandidateBox(lo, hi, root,
                               uniqueRootProven ? LC_CurveOffsetCuspCandidateKind::CertifiedUniqueBracket
                                                : LC_CurveOffsetCuspCandidateKind::SampledSignChange,
                               cuspDiagnostics);
        return LC_CurveOffsetStatus::Ok;
    }

    /** Bisect a unique root after interval bounds have certified its bracket signs. */
    LC_CurveOffsetStatus bisectCertifiedCusp(
        double lo, double hi, const int signLo, const int signHi, std::vector<double>& cusps,
        LC_CurveOffsetCuspIsolationDiagnostics* cuspDiagnostics) const {
        if (!(lo < hi) || signLo == signHi) {
            return LC_CurveOffsetStatus::AmbiguousRegularity;
        }
        int lowSign = signLo;
        int highSign = signHi;
        while (true) {
            const double mid = lo + 0.5 * (hi - lo);
            if (!(mid > lo && mid < hi)) {
                break;
            }
            const double g = factorNumeratorAt(mid, LC_CurveEvaluationSide::Right);
            if (!std::isfinite(g)) {
                return LC_CurveOffsetStatus::AmbiguousRegularity;
            }
            if (g == 0.0) {
                lo = hi = mid;
                break;
            }
            const int midSign = std::signbit(g) ? -1 : 1;
            if (midSign == lowSign) {
                lo = mid;
            }
            else if (midSign == highSign) {
                hi = mid;
            }
            else {
                return LC_CurveOffsetStatus::AmbiguousRegularity;
            }
        }
        const double root = lo + 0.5 * (hi - lo);
        if (!std::isfinite(root)) {
            return LC_CurveOffsetStatus::AmbiguousRegularity;
        }
        cusps.push_back(root);
        recordCuspCandidateBox(lo, hi, root,
                               LC_CurveOffsetCuspCandidateKind::CertifiedUniqueBracket,
                               cuspDiagnostics);
        return LC_CurveOffsetStatus::Ok;
    }

    void recordCuspCandidateBox(
        const double t0, const double t1, const double parameter,
        const LC_CurveOffsetCuspCandidateKind kind,
        LC_CurveOffsetCuspIsolationDiagnostics* cuspDiagnostics) const {
        if (cuspDiagnostics == nullptr) return;
        std::size_t span = std::numeric_limits<std::size_t>::max();
        const std::vector<double>& breaks = m_source.breaks();
        for (std::size_t index = 0; index + 1 < breaks.size(); ++index) {
            if (breaks[index] < breaks[index + 1] && t0 >= breaks[index] &&
                t1 <= breaks[index + 1]) {
                span = index;
                break;
            }
        }
        if (span == std::numeric_limits<std::size_t>::max() &&
            parameter >= breaks.front() && parameter <= breaks.back()) {
            span = parameter == breaks.back()
                       ? breaks.size() - 2
                       : static_cast<std::size_t>(
                             std::upper_bound(breaks.begin(), breaks.end(), parameter) -
                             breaks.begin() - 1);
        }
        cuspDiagnostics->candidateBoxes.push_back({span, t0, t1, parameter, kind});
    }

    /**
     * Why a leaf could not be proved regular once it can no longer be split. A
     * sampled zero tangent, or a zero or sign change of 1 - d kappa, confirms a
     * singularity; otherwise the interval bounds were only too wide, as they are
     * next to a root, or at a zero that touches without changing sign. The
     * samples spread out from the leaf over its span, since the unproved leaf a
     * root leaves behind need not contain it.
     */
    LC_CurveOffsetStatus irregularity(const Leaf& leaf, const bool speedProved, const double spanStart,
                                      const double spanEnd) const {
        std::vector<double> ts{spanStart, spanEnd, leaf.t0, leaf.t1};
        const double width = leaf.t1 - leaf.t0;
        const double centre = leaf.t0 + 0.5 * width;
        for (double reach = width; reach < spanEnd - spanStart; reach *= 2.0) {
            ts.push_back(centre - reach);
            ts.push_back(centre + reach);
        }
        constexpr int grid = 64;
        for (int k = 1; k < grid; ++k) {
            ts.push_back(spanStart + (spanEnd - spanStart) * k / grid);
        }
        ts.push_back(centre);
        ts.erase(std::remove_if(ts.begin(), ts.end(), [&](const double t) { return t < spanStart || t > spanEnd; }),
                 ts.end());
        std::sort(ts.begin(), ts.end());
        ts.erase(std::unique(ts.begin(), ts.end()), ts.end());

        auto sideAt = [&](const double t) {
            return (t == spanStart) ? LC_CurveEvaluationSide::Right
                   : (t == spanEnd) ? LC_CurveEvaluationSide::Left
                                    : LC_CurveEvaluationSide::Interior;
        };
        // a vanishing source tangent is the root cause wherever it shows: next to
        // it the curvature, and so 1 - d kappa, swings through zero as well
        for (const double t : ts) {
            if (!(speedAt(t, sideAt(t)) > m_speedFloor)) {
                return LC_CurveOffsetStatus::UndefinedTangent;
            }
        }
        if (!speedProved) {
            return LC_CurveOffsetStatus::AmbiguousRegularity;
        }
        double previous = std::numeric_limits<double>::quiet_NaN();
        for (const double t : ts) {
            const double g = factorNumeratorAt(t, sideAt(t));
            if (!std::isfinite(g)) {
                return LC_CurveOffsetStatus::AmbiguousRegularity;
            }
            if (g == 0.0 || (std::isfinite(previous) && std::signbit(g) != std::signbit(previous))) {
                return LC_CurveOffsetStatus::SingularOffset;
            }
            previous = g;
        }
        return LC_CurveOffsetStatus::AmbiguousRegularity;
    }

    static RS_Vector bezierAt(const std::array<RS_Vector, 4>& b, const double s) {
        const double r = 1.0 - s;
        return b[0] * (r * r * r) + b[1] * (3.0 * r * r * s) + b[2] * (3.0 * r * s * s) + b[3] * (s * s * s);
    }

    static RS_Vector bezierDerivative(const std::array<RS_Vector, 4>& b, const double s) {
        const double r = 1.0 - s;
        return ((b[1] - b[0]) * (r * r) + (b[2] - b[1]) * (2.0 * r * s) + (b[3] - b[2]) * (s * s)) * 3.0;
    }

    struct Check {
        LC_CurveOffsetStatus status{LC_CurveOffsetStatus::Ok};
        double worstError{0.0};
        /** Where the positional or angular excess is largest: the place to split. */
        double worstS{0.5};
        bool failed{false};
    };

    /**
     * Compares the piece with the exact offset at local parameters @p nodes, in
     * coordinates relative to @p origin to keep a small offset from drowning in
     * large world coordinates. Its tangent is compared too, unless
     * @p positionOnly, weighted by how far the offset moves over the piece at
     * that rate against the fit tolerance: where the offset all but stops, near
     * a cusp or a stall, the exact tangent is mostly cancellation, and a piece
     * shorter than the fit tolerance has a tangent no subdivision can resolve.
     */
    Check check(const Leaf& leaf, const std::array<RS_Vector, 4>& local, const RS_Vector& origin,
                const double* nodes, const size_t count, const bool positionOnly) {
        Check result;
        const double h = leaf.t1 - leaf.t0;
        double worstExcess = 0.0;
        for (size_t i = 0; i < count; ++i) {
            const double s = nodes[i];
            OffsetJet exact;
            result.status = offsetJet(leaf.t0 + s * h, LC_CurveEvaluationSide::Interior, exact);
            if (result.status != LC_CurveOffsetStatus::Ok) {
                return result;
            }
            const double error = bezierAt(local, s).distanceTo(exact.point - origin);
            const double motion = exact.first.magnitude() * h / m_options.tolerance.fit;
            const double angle = positionOnly ? 0.0
                                              : angleBetweenVectors(bezierDerivative(local, s), exact.first) *
                                                    std::min(1.0, motion);
            const double excess = std::max(error / m_options.tolerance.fit, angle / m_options.angleTolerance);
            result.worstError = std::max(result.worstError, error);
            if (excess > worstExcess) {
                worstExcess = excess;
                result.worstS = s;
            }
        }
        result.failed = worstExcess > 1.0;
        return result;
    }

    LC_CurveOffsetStatus fitSpan(const size_t span, const double a, const double b, LC_OffsetBranch& branch) {
        // Independent validation nodes: Chebyshev points plus a low-discrepancy
        // sequence seeded by the span, neither used to place the first split.
        static constexpr double splitNodes[] = {0.125, 0.25, 0.5, 0.75, 0.875};
        double validationNodes[11];
        for (int k = 1; k <= 7; ++k) {
            validationNodes[k - 1] = 0.5 * (1.0 - std::cos((2.0 * k - 1.0) * M_PI / 14.0));
        }
        const double golden = 0.6180339887498949;
        double seed = std::fmod(0.5 + golden * static_cast<double>(span + 1), 1.0);
        for (int k = 0; k < 4; ++k) {
            seed = std::fmod(seed + golden, 1.0);
            validationNodes[7 + k] = 0.02 + 0.96 * seed;
        }

        std::vector<Leaf> stack{{a, b, 0}};
        while (!stack.empty()) {
            const Leaf leaf = stack.back();
            stack.pop_back();

            OffsetJet q0;
            OffsetJet q1;
            LC_CurveOffsetStatus status = offsetJet(leaf.t0, LC_CurveEvaluationSide::Right, q0);
            if (status == LC_CurveOffsetStatus::Ok) {
                status = offsetJet(leaf.t1, LC_CurveEvaluationSide::Left, q1);
            }
            if (status != LC_CurveOffsetStatus::Ok) {
                return status;
            }
            const double h = leaf.t1 - leaf.t0;
            const std::array<RS_Vector, 4> piece = hermitePiece(q0.point, q0.first, q1.point, q1.first, h);
            const RS_Vector origin = (q0.point + q1.point) * 0.5;
            const std::array<RS_Vector, 4> local{piece[0] - origin, piece[1] - origin, piece[2] - origin,
                                                 piece[3] - origin};

            const bool tiny = local[0].distanceTo(local[1]) + local[1].distanceTo(local[2]) +
                                  local[2].distanceTo(local[3]) <= m_options.tolerance.fit;
            Check fit = check(leaf, local, origin, splitNodes, std::size(splitNodes), tiny);
            if (fit.status != LC_CurveOffsetStatus::Ok) {
                return fit.status;
            }
            if (!fit.failed) {
                fit = check(leaf, local, origin, validationNodes, std::size(validationNodes), tiny);
                if (fit.status != LC_CurveOffsetStatus::Ok) {
                    return fit.status;
                }
            }
            if (fit.failed) {
                if (leaf.depth >= m_options.maxSubdivisionDepth) {
                    return LC_CurveOffsetStatus::ToleranceNotMet;
                }
                split(stack, leaf, fit.worstS);
                continue;
            }

            // Charge fitted pieces here. Only materialized chains consume the root budget.
            if (m_pieces >= m_budget.maxCubicPieces) {
                return LC_CurveOffsetStatus::LimitExceeded;
            }
            LC_OffsetCubicPiece cubic;
            cubic.provenance = {span, leaf.t0, leaf.t1, m_d, true};
            cubic.bezier = piece;
            if (!branch.cubicPieces.empty()) {
                // neighbours share their end exactly; within a span the two
                // evaluations agree, across a join they differ by rounding
                const RS_Vector& previous = branch.cubicPieces.back().bezier[3];
                if (previous.distanceTo(cubic.bezier[0]) > m_options.tolerance.nodeMerge) {
                    return LC_CurveOffsetStatus::DiscontinuousNormal;
                }
                cubic.bezier[0] = previous;
            }
            branch.cubicPieces.push_back(cubic);
            ++m_pieces;
            m_maxError = std::max(m_maxError, fit.worstError);
        }
        return LC_CurveOffsetStatus::Ok;
    }

    /** Splits the leaf at local parameter s, kept away from its ends; the left
     *  half is taken first, so pieces come out in parameter order. */
    static void split(std::vector<Leaf>& stack, const Leaf& leaf, double s) {
        s = std::clamp(s, 0.125, 0.875);
        const double mid = leaf.t0 + s * (leaf.t1 - leaf.t0);
        stack.push_back({mid, leaf.t1, leaf.depth + 1});
        stack.push_back({leaf.t0, mid, leaf.depth + 1});
    }

    const OffsetSource& m_source;
    const double m_d;
    const LC_CurveOffsetOptions& m_options;
    const LC_OffsetSourceBudget& m_budget;
    const double m_speedFloor;
    double m_maxError{0.0};
    std::size_t m_samples{0};
    std::size_t m_pieces{0};
};

/**
 * The source's joins, and for a closed source its seam. The curve must be
 * continuous there. Where its tangent direction is continuous within the angle
 * tolerance, and the offset gap that angle opens within the merge budget, the
 * join is smooth; otherwise it is a corner, which fails the request unless
 * @p policy rounds it (@p joins, by break index, the seam at index 0). The
 * curvature may jump at a smooth join (quadratic segments meet only C1):
 * where 1 - d kappa changes sign across it, the offset turns back there, a
 * cusp no box inside either span can see. @p cusps marks those joins.
 */
LC_CurveOffsetStatus checkJoins(const OffsetSource& source, const double d, const LC_CurveOffsetOptions& options,
                                const KinkPolicy policy, std::vector<bool>& cusps, std::vector<SourceJoin>& joins) {
    const std::vector<double>& breaks = source.breaks();
    cusps.assign(breaks.size(), false);
    joins.assign(breaks.size(), SourceJoin{});
    auto checkJoin = [&](const double left, const double right, const bool seam, const size_t index) {
        LC_CurveJet l;
        LC_CurveJet r;
        if (!source.jet(left, LC_CurveEvaluationSide::Left, l) || !source.jet(right, LC_CurveEvaluationSide::Right, r)) {
            return LC_CurveOffsetStatus::InvalidSource;
        }
        // apart by rounding, or across a stationary stretch cut out of the source (RegularSource)
        const double gap = l.point.distanceTo(r.point);
        if (gap > options.tolerance.nodeMerge) {
            // only a closed flag can claim a join whose ends are apart
            return seam ? LC_CurveOffsetStatus::InvalidSource : LC_CurveOffsetStatus::DiscontinuousNormal;
        }
        if (!(dot(l.first, l.first) > 0.0) || !(dot(r.first, r.first) > 0.0)) {
            return LC_CurveOffsetStatus::UndefinedTangent;
        }
        const double angle = angleBetweenVectors(l.first, r.first);
        if (angle > options.angleTolerance || gap + std::abs(d) * angle > options.tolerance.nodeMerge) {
            if (policy == KinkPolicy::Refuse) {
                return LC_CurveOffsetStatus::DiscontinuousNormal;
            }
            SourceJoin& join = joins[index];
            join.point = r.point;
            join.sourceParameter = breaks[index];
            join.before = l.first / l.first.magnitude();
            join.after = r.first / r.first.magnitude();
            // the two offsets' ends, d N apart on either side, 2 |d| sin(angle / 2) apart
            join.kind = (gap + 2.0 * std::abs(d) * std::sin(0.5 * angle) <= 2.0 * options.tolerance.nodeMerge)
                            ? SourceJoin::Kind::Snap
                            : SourceJoin::Kind::Kink;
            return LC_CurveOffsetStatus::Ok;
        }
        // 1 - d kappa's numerator, and a bound on its rounding error: within
        // it the sign is noise, as at a curvature maximum on a knot at d = rho
        auto factorNumerator = [d](const LC_CurveJet& jet, double& noise) {
            const double s2 = dot(jet.first, jet.first);
            const double s = std::sqrt(s2);
            noise = 64.0 * g_eps * (s2 * s + std::abs(d) * s * jet.second.magnitude());
            return s2 * s - d * cross(jet.first, jet.second);
        };
        double noiseBefore = 0.0;
        double noiseAfter = 0.0;
        const double before = factorNumerator(l, noiseBefore);
        const double after = factorNumerator(r, noiseAfter);
        if (!(std::isfinite(before) && std::isfinite(after))) {
            return LC_CurveOffsetStatus::AmbiguousRegularity;
        }
        // A root at the join itself, a value within its noise on one side, is
        // left to the boxes next to it, resolved as a cusp or a stall there.
        cusps[index] = std::abs(before) > noiseBefore && std::abs(after) > noiseAfter &&
                       std::signbit(before) != std::signbit(after);
        return LC_CurveOffsetStatus::Ok;
    };
    for (size_t i = 1; i + 1 < breaks.size(); ++i) {
        const LC_CurveOffsetStatus status = checkJoin(breaks[i], breaks[i], false, i);
        if (status != LC_CurveOffsetStatus::Ok) {
            return status;
        }
    }
    if (source.closed()) {
        return checkJoin(breaks.back(), breaks.front(), true, 0);
    }
    return LC_CurveOffsetStatus::Ok;
}

// ---------------------------------------------------------------------------
// Noding (plan 5.10, 5.11)
// ---------------------------------------------------------------------------

/**
 * Where each branch runs on into another: itself when closed; across a cusp
 * the next one, which starts where it ends, and for a closed source the last
 * into the first.
 */
std::vector<std::ptrdiff_t> branchSuccessors(const std::vector<LC_OffsetBranch>& branches) {
    std::vector<std::ptrdiff_t> next(branches.size(), -1);
    for (size_t b = 0; b < branches.size(); ++b) {
        if (branches[b].closed) {
            next[b] = static_cast<std::ptrdiff_t>(b);
            continue;
        }
        // across a cusp the next branch starts where this one ends; once a
        // reversed branch is dropped, its neighbours' cusp ends are free
        const size_t n = (b + 1 < branches.size()) ? b + 1 : 0;
        if (branches[b].endEnd == LC_OffsetBranchEnd::Cusp && branches[n].startEnd == LC_OffsetBranchEnd::Cusp &&
            n != b && branches[b].cubicPieces.back().bezier[3] == branches[n].cubicPieces.front().bezier[0]) {
            next[b] = static_cast<std::ptrdiff_t>(n);
        }
    }
    return next;
}


/** The Direct branches at signed distance @p d, before any noding. */
LC_CurveOffsetStatus directBranches(const OffsetSource& source, const SourceScale& scale, const double d,
                                    const LC_CurveOffsetOptions& options, const LC_OffsetSourceBudget& budget,
                                    const KinkPolicy policy, std::vector<LC_OffsetBranch>& branches,
                                    double& maxError, std::size_t& samples,
                                    LC_CurveOffsetCuspIsolationDiagnostics* cuspDiagnostics) {
    const std::vector<double>& breaks = source.breaks();
    const double domain = breaks.back() - breaks.front();
    branches.clear();
    RS_Vector start;
    RS_Vector end;
    if (source.straightSegment(start, end)) {
        // exact: a straight segment moved along its constant normal
        const RS_Vector direction = end - start;
        const double length = direction.magnitude();
        if (!(length > scale.numericFloor)) {
            return LC_CurveOffsetStatus::UndefinedTangent;
        }
        const RS_Vector shift = RS_Vector{-direction.y, direction.x} * (d / length);
        const RS_Vector a = start + shift;
        const RS_Vector b = end + shift;
        LC_OffsetBranch branch;
        LC_OffsetCubicPiece piece;
        piece.provenance = {0, breaks.front(), breaks.back(), d, true};
        piece.bezier = {a, a + (b - a) / 3.0, b - (b - a) / 3.0, b};
        for (RS_Vector& v : piece.bezier) {
            v.z = 0.0;
        }
        branch.cubicPieces.push_back(piece);
        branch.straight = true;
        branches.push_back(std::move(branch));
        maxError = 0.0;
        return LC_CurveOffsetStatus::Ok;
    }
    std::vector<bool> joinCusps;
    std::vector<SourceJoin> joins;
    const LC_CurveOffsetStatus joined = checkJoins(source, d, options, policy, joinCusps, joins);
    if (joined != LC_CurveOffsetStatus::Ok) {
        return joined;
    }
    BranchBuilder builder{source, d, options, budget, scale.numericFloor / domain};
    const LC_CurveOffsetStatus status =
        builder.build(joinCusps, joins, branches, cuspDiagnostics);
    samples = builder.samples();
    maxError = builder.maxObservedError();
    return status;
}


} // namespace LC_CurveOffsetInternal
