/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef LC_CURVEOFFSETENGINE_H
#define LC_CURVEOFFSETENGINE_H

// The offset engine's stages, shared by the lc_curveoffset*.cpp files only.

#include <array>
#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

#include "lc_curveoffset.h"
#include "lc_curveoffsetadapters.h"
#include "lc_parametriccurveintersection.h"

namespace LC_CurveOffsetInternal {

/** World-space scales the tolerances are derived from (plan 5.8). */
struct SourceScale {
    double feature{0.0};
    double coordinate{0.0};
    // Position comparisons include the drawing origin; tangent checks do not.
    double numericFloor{0.0};
    double tangentFloor{0.0};
};

struct OffsetJet {
    RS_Vector point;
    RS_Vector first;
};

/** How the source goes on at a break: smoothly, or turning a corner. */
struct SourceJoin {
    enum class Kind {
        Smooth,
        /** A corner whose offsets leave a gap or overlap by more than twice the merge tolerance. */
        Kink,
        /** A corner whose offsets meet within twice the merge tolerance: closed at their middle. */
        Snap
    };
    Kind kind{Kind::Smooth};
    RS_Vector point{false};
    double sourceParameter{std::numeric_limits<double>::quiet_NaN()};
    /** Unit tangents before and after it. */
    RS_Vector before{false};
    RS_Vector after{false};
};

/** How the joins are handled: a kink fails the request, or its corner is rounded. */
enum class KinkPolicy {
    Refuse,
    Round
};

/**
 * Makes every intersection occurrence a shared end of the pieces of its branch:
 * a piece is refitted as two pieces meeting at the node, or an end that
 * already lies there is moved onto it. Both occurrences of a node share one
 * point. An occurrence's parameter is its branch's in @p curves, which were
 * built from @p branches before any of them was split.
 */
struct Occurrence {
    size_t branch;
    double t;
    RS_Vector point;
};

enum class Visibility {
    Visible,
    Hidden,
    Undecided
};

class OffsetCurves;

bool computeScale(const OffsetSource& source, const double distanceMagnitude, SourceScale& scale);

bool validDirectOptions(const LC_CurveOffsetOptions& o);

/** Owned, head-to-tail polyline for trimmed setup and exact materialization. */
std::unique_ptr<RS_Entity> normalizedPolyline(const RS_Polyline& source);

/** Trimmed offsets as exact line/arc chains. Internal to Modify, with no change to spline output. */
LC_CurveOffsetMaterializationResult createTrimmedPolylines(const RS_Polyline& source,
                                                         const LC_CurveOffsetRequest& request,
                                                         const LC_CurveOffsetOptions& options,
                                                         const LC_OffsetSourceBudget& budget, bool miter = false);

LC_OffsetSideResolution resolveSideImpl(const OffsetSource& source, const RS_Vector& p,
                                        const LC_CurveOffsetTolerances& tolerance);

LC_CurveOffsetStatus computeOffsetJet(const OffsetSource& source, const double d, const double speedFloor,
                                      const double t, const LC_CurveEvaluationSide side, OffsetJet& out);

std::array<RS_Vector, 4> hermitePiece(const RS_Vector& a, const RS_Vector& da, const RS_Vector& b,
                                      const RS_Vector& db, const double h);

std::array<RS_Vector, 4> arcPiece(const RS_Vector& c, const double r, const double a0, const double a1);

bool cornerArc(const SourceJoin& join, const RS_Vector& end, const RS_Vector& start, const double d,
               const LC_CurveOffsetOptions& options, std::vector<LC_OffsetCubicPiece>& arc);

LC_CurveOffsetStatus checkJoins(const OffsetSource& source, const double d, const LC_CurveOffsetOptions& options,
                                const KinkPolicy policy, std::vector<bool>& cusps, std::vector<SourceJoin>& joins);

std::vector<std::ptrdiff_t> branchSuccessors(const std::vector<LC_OffsetBranch>& branches);

LC_CurveOffsetStatus directBranches(const OffsetSource& source, const SourceScale& scale, const double d,
                                    const LC_CurveOffsetOptions& options, const LC_OffsetSourceBudget& budget,
                                    const KinkPolicy policy, std::vector<LC_OffsetBranch>& branches,
                                    double& maxError, std::size_t& samples,
                                    LC_CurveOffsetCuspIsolationDiagnostics* cuspDiagnostics = nullptr);

LC_CurveOffsetStatus fromIntersectionStatus(const LC_IntersectionStatus status);

LC_CurveOffsetStatus insertOccurrences(const OffsetSource& source, const OffsetCurves& curves, const double d,
                                       const double speedFloor, const LC_CurveOffsetOptions& options,
                                       const std::vector<Occurrence>& occurrences,
                                       std::vector<LC_OffsetBranch>& branches);

void recordIntersectionDiagnostics(LC_CurveOffsetGeometryResult::IntersectionDiagnostics& diagnostics, const LC_IntersectionResult& result,
                                   const LC_CurveOffsetGeometryResult::IntersectionDiagnostics::Stage stage);

bool exactPolylineSelfNoding(const OffsetSource& source, const PolylineOffsetSource& polyline,
                             const LC_IntersectionOptions& options,
                             const double evaluationTolerance,
                             const LC_IntersectionWorkStats& priorWork,
                             LC_IntersectionResult& result);

LC_CurveOffsetStatus nodeBranches(const OffsetSource& source, const double d, const double speedFloor,
                                  const LC_CurveOffsetOptions& options, std::vector<LC_OffsetBranch>& branches,
                                  LC_CurveOffsetGeometryResult& result);

Visibility visibility(const OffsetSource& source, const std::vector<std::pair<double, double>>& intervals,
                      const RS_Vector& p, const double rho, std::size_t& boxes, const std::size_t maxBoxes);

LC_CurveOffsetStatus removeLocalLoops(const OffsetSource& source, const double d, const double speedFloor,
                                      const LC_CurveOffsetOptions& options, std::vector<LC_OffsetBranch>& branches,
                                      std::size_t& removed);

LC_CurveOffsetStatus trimBranches(const OffsetSource& source, const SourceScale& scale, const double d,
                                  const LC_CurveOffsetOptions& options, std::vector<LC_OffsetBranch>& branches,
                                  LC_CurveOffsetGeometryResult& result);

LC_CurveOffsetStatus windingNumber(const OffsetSource& source, const RS_Vector& p, int& winding,
                                   std::size_t& boxes, std::size_t maxBoxes, double clearance = 0.0);

bool included(const int winding, const LC_CurveFillRule rule);

LC_CurveOffsetStatus regionBoundary(const OffsetSource& source, const SourceScale& scale, const double magnitude,
                                    const bool dilate, const LC_CurveOffsetOptions& requestedOptions,
                                    const LC_OffsetSourceBudget& budget, std::vector<LC_OffsetBranch>& cycles,
                                    LC_CurveOffsetGeometryResult& result, const bool normalized = false,
                                    const double frameError = 0.0);

std::optional<LC_CurveOffsetStatus> roundOffsetStrictlyConvexPolyline(
    const std::vector<RS_Vector>& vertices, const std::vector<double>& breaks, const double signedDistance,
    const LC_CurveOffsetOptions& options, const LC_OffsetSourceBudget& budget,
    std::vector<LC_OffsetBranch>& branches);

/**
 * The exact offset of the branches, Q = C + d N with Q' = (1 - d kappa) C',
 * over the source parameter intervals of their pieces, and the arcs of their
 * round corners: one segment for each run of pieces within a source span or
 * on one arc. A branch runs over a parameter of its own, which increases along
 * it: the source parameter, continued past a closed source's seam by the
 * domain's length and past a round corner by the angle it turns.
 */
class OffsetCurves final : public LC_ParametricCurves {
public:
    /** What a branch parameter stands for on its segment. */
    struct Place {
        bool arc{false};
        /** The arc's centre, for a corner. */
        RS_Vector centre{false};
        /** The source parameter, or the angle on the arc. */
        double own{0.0};
        /** The source parameter there; at a corner, the corner's. */
        double sourceParameter{0.0};
    };

    OffsetCurves(const OffsetSource& source, const double d, const double speedFloor,
                 const std::vector<LC_OffsetBranch>& branches)
        : m_source{source},
          m_d{d},
          m_speedFloor{speedFloor},
          m_next{branchSuccessors(branches)} {
        const double period = source.breaks().back() - source.breaks().front();
        const auto* polyline = d != 0.0 ? asPolylineSource(source) : nullptr;
        for (size_t b = 0; b < branches.size(); ++b) {
            double shift = 0.0;
            double reached = 0.0;
            bool started = false;
            for (const LC_OffsetCubicPiece& piece : branches[b].cubicPieces) {
                const LC_OffsetBranchProvenance& p = piece.provenance;
                const bool extends = started && m_segments.back().branch == b;
                if (p.arcCentre.valid) {
                    const double width = std::abs(p.sourceT1 - p.sourceT0);
                    if (extends && m_parts.back().arc && m_parts.back().centre == p.arcCentre &&
                        m_parts.back().a1 == p.sourceT0) {
                        m_segments.back().t1 += width;
                        m_parts.back().a1 = p.sourceT1;
                    }
                    else {
                        m_segments.push_back(LC_ParametricSegment{b, reached, reached + width});
                        Part part;
                        part.arc = true;
                        part.centre = p.arcCentre;
                        part.a0 = p.sourceT0;
                        part.a1 = p.sourceT1;
                        part.corner = started ? reached - shift : std::numeric_limits<double>::quiet_NaN();
                        m_parts.push_back(part);
                    }
                    reached += width;
                    shift += width;
                    started = true;
                    continue;
                }
                double s0 = p.sourceT0 + shift;
                if (started && s0 < reached) {
                    shift += period; // past a closed source's seam
                    s0 += period;
                }
                if (extends && m_parts.back().arc && std::isnan(m_parts.back().corner)) {
                    m_parts.back().corner = p.sourceT0;
                }
                if (extends && !m_parts.back().arc && m_parts.back().span == p.sourceSpan &&
                    m_parts.back().t1 == p.sourceT0) {
                    m_segments.back().t1 = p.sourceT1 + shift;
                    m_parts.back().t1 = p.sourceT1;
                }
                else {
                    m_segments.push_back(LC_ParametricSegment{b, s0, p.sourceT1 + shift});
                    Part part;
                    part.span = p.sourceSpan;
                    part.t0 = p.sourceT0;
                    part.t1 = p.sourceT1;
                    LC_OffsetSegment arc;
                    part.shrinkingArc = polyline && polyline->circularOffsetSpan(part.t0, part.t1, 0.0, arc)
                                        && arc.sweep * d > 0.0;
                    m_parts.push_back(part);
                }
                reached = p.sourceT1 + shift;
                started = true;
            }
        }
    }

    const std::vector<LC_ParametricSegment>& segments() const override {
        return m_segments;
    }

    std::size_t branchCount() const override {
        return m_next.size();
    }

    std::ptrdiff_t next(const std::size_t branch) const override {
        return m_next[branch];
    }

    /** What the branch parameter @p s stands for; false if no segment of the branch holds it. */
    bool locate(const std::size_t branch, const double s, Place& place) const {
        for (size_t k = 0; k < m_segments.size(); ++k) {
            const LC_ParametricSegment& segment = m_segments[k];
            const double width = segment.t1 - segment.t0;
            const double parameterScale = std::max({std::abs(s), std::abs(segment.t0),
                std::abs(segment.t1), std::abs(width), std::numeric_limits<double>::min()});
            const double roundoff = 16.0 * std::numeric_limits<double>::epsilon() * parameterScale;
            const double slack = std::min(roundoff, width * 0.25);
            if (segment.branch != branch || s < segment.t0 - slack || s > segment.t1 + slack) {
                continue;
            }
            const double bounded = std::clamp(s, segment.t0, segment.t1);
            const Part& part = m_parts[k];
            place.arc = part.arc;
            if (part.arc) {
                place.centre = part.centre;
                place.own = angleAt(k, bounded);
                place.sourceParameter = part.corner;
            }
            else {
                place.centre = RS_Vector{false};
                place.own = sourceAt(k, bounded);
                place.sourceParameter = place.own;
            }
            return true;
        }
        return false;
    }

    bool evaluate(const std::size_t segment, const double t, RS_Vector& point, RS_Vector& derivative) const override {
        const LC_ParametricSegment& s = m_segments[segment];
        const Part& part = m_parts[segment];
        if (part.arc) {
            const double angle = angleAt(segment, t);
            const double r = std::abs(m_d);
            const double rate = (part.a1 < part.a0) ? -r : r;
            point = part.centre + RS_Vector{std::cos(angle), std::sin(angle)} * r;
            derivative = RS_Vector{-std::sin(angle), std::cos(angle)} * rate;
            return true;
        }
        const LC_CurveEvaluationSide side = (t == s.t0)   ? LC_CurveEvaluationSide::Right
                                            : (t == s.t1) ? LC_CurveEvaluationSide::Left
                                                          : LC_CurveEvaluationSide::Interior;
        OffsetJet q;
        if (computeOffsetJet(m_source, m_d, m_speedFloor, sourceAt(segment, t), side, q) !=
            LC_CurveOffsetStatus::Ok) {
            return false;
        }
        point = q.point;
        derivative = q.first;
        return true;
    }

    bool bound(const std::size_t segment, const double sa, const double sb, LC_Interval& x, LC_Interval& y,
               LC_Interval& dx, LC_Interval& dy) const override {
        const Part& part = m_parts[segment];
        if (part.arc) {
            const double alpha = angleAt(segment, sa);
            const double beta = angleAt(segment, sb);
            const LC_Interval r = LC_Interval::point(std::abs(m_d));
            const LC_Interval c = boundCos(std::min(alpha, beta), std::max(alpha, beta));
            const LC_Interval s = boundCos(std::min(alpha, beta) - 0.5 * M_PI, std::max(alpha, beta) - 0.5 * M_PI);
            const LC_Interval pad = LC_Interval::hull(-8.0 * g_eps, 8.0 * g_eps);
            x = LC_Interval::point(part.centre.x) + r * (c + pad);
            y = LC_Interval::point(part.centre.y) + r * (s + pad);
            dx = -(r * (s + pad));
            dy = r * (c + pad);
            if (part.a1 < part.a0) {
                dx = -dx;
                dy = -dy;
            }
            return true;
        }
        const double a = sourceAt(segment, sa);
        const double b = sourceAt(segment, sb);
        LC_CurveJetBounds c;
        // Only a shrinking arc needs the tighter product bounds near collapse.
        // Keep ordinary bounds for source intersections and other spans.
        if (!(part.shrinkingArc ? m_source.boundJetWithProducts(a, b, c) : m_source.boundJet(a, b, c)))
            return false;
        const LC_Interval speed2 = c.speedSquared();
        if (!speed2.isPositive()) {
            return false;
        }
        const LC_Interval speed = sqrt(speed2);
        const LC_Interval d = LC_Interval::point(m_d);
        const LC_Interval factor = c.offsetFactorNumerator(m_d) / (speed2 * speed);
        dx = factor * c.dx;
        dy = factor * c.dy;
        // C + d N bounds each term apart, which next to a cusp, where the two
        // nearly cancel, is far wider than the offset's own motion; the mean
        // value form Q(m) + Q'([a, b]) ([a, b] - m) is not. Both enclose Q.
        x = c.x - d * c.dy / speed;
        y = c.y + d * c.dx / speed;
        const double m = a + 0.5 * (b - a);
        OffsetJet q;
        if (computeOffsetJet(m_source, m_d, m_speedFloor, m, LC_CurveEvaluationSide::Interior, q) ==
            LC_CurveOffsetStatus::Ok) {
            const double margin = 64.0 * g_eps * (std::abs(q.point.x) + std::abs(q.point.y) + std::abs(m_d));
            const LC_Interval step = LC_Interval::hull(a - m, b - m);
            const LC_Interval mx = LC_Interval::hull(q.point.x - margin, q.point.x + margin) + dx * step;
            const LC_Interval my = LC_Interval::hull(q.point.y - margin, q.point.y + margin) + dy * step;
            x = narrowed(x, mx);
            y = narrowed(y, my);
        }
        return true;
    }

private:
    /** What a segment follows: the offset over source parameters t0 to t1, or an arc. */
    struct Part {
        bool arc{false};
        bool shrinkingArc{false};
        size_t span{0};
        double t0{0.0};
        double t1{0.0};
        RS_Vector centre{false};
        /** The arc's angles at the segment's start and end. */
        double a0{0.0};
        double a1{0.0};
        /** The source parameter of the corner an arc rounds. */
        double corner{0.0};
    };

    /**
     * The source parameter at branch parameter @p s: from the segment's start,
     * exact at both ends and never past them, so that a box never crosses the
     * knot at a span's end by rounding.
     */
    double sourceAt(const std::size_t segment, const double s) const {
        const LC_ParametricSegment& seg = m_segments[segment];
        const Part& part = m_parts[segment];
        if (s == seg.t0) {
            return part.t0;
        }
        if (s == seg.t1) {
            return part.t1;
        }
        return std::clamp(part.t0 + (s - seg.t0), part.t0, part.t1);
    }

    double angleAt(const std::size_t segment, const double s) const {
        const LC_ParametricSegment& seg = m_segments[segment];
        const Part& part = m_parts[segment];
        if (s == seg.t1) {
            return part.a1;
        }
        return part.a0 + (s - seg.t0) * (part.a1 < part.a0 ? -1.0 : 1.0);
    }

    /** The common part of two enclosures of one value; either one if rounding left them apart. */
    static LC_Interval narrowed(const LC_Interval& a, const LC_Interval& b) {
        if (!a.isValid() || !b.isValid() || a.hi() < b.lo() || b.hi() < a.lo()) {
            return a.isValid() ? a : b;
        }
        return LC_Interval::hull(std::max(a.lo(), b.lo()), std::min(a.hi(), b.hi()));
    }

    const OffsetSource& m_source;
    const double m_d;
    const double m_speedFloor;
    std::vector<std::ptrdiff_t> m_next;
    std::vector<LC_ParametricSegment> m_segments;
    std::vector<Part> m_parts;
};

/**
 * Several curve sets as one, their branches numbered in the given order, with
 * joins across sets: each link runs the end of one branch into another's
 * start.
 */
class CompositeCurves final : public LC_ParametricCurves {
public:
    explicit CompositeCurves(std::vector<const LC_ParametricCurves*> parts,
                             std::vector<std::pair<std::size_t, std::size_t>> links = {})
        : m_parts{std::move(parts)},
          m_links{std::move(links)} {
        size_t offset = 0;
        for (size_t p = 0; p < m_parts.size(); ++p) {
            m_offsets.push_back(offset);
            const std::vector<LC_ParametricSegment>& segments = m_parts[p]->segments();
            for (size_t s = 0; s < segments.size(); ++s) {
                m_segments.push_back({segments[s].branch + offset, segments[s].t0, segments[s].t1});
                m_origin.emplace_back(p, s);
            }
            offset += m_parts[p]->branchCount();
        }
        m_branches = offset;
    }

    const std::vector<LC_ParametricSegment>& segments() const override {
        return m_segments;
    }

    std::size_t branchCount() const override {
        return m_branches;
    }

    std::ptrdiff_t next(const std::size_t branch) const override {
        for (const auto& [from, to] : m_links) {
            if (from == branch) {
                return static_cast<std::ptrdiff_t>(to);
            }
        }
        size_t p = m_parts.size() - 1;
        while (m_offsets[p] > branch) {
            --p;
        }
        const std::ptrdiff_t local = m_parts[p]->next(branch - m_offsets[p]);
        return local < 0 ? -1 : local + static_cast<std::ptrdiff_t>(m_offsets[p]);
    }

    bool evaluate(const std::size_t segment, const double t, RS_Vector& point, RS_Vector& derivative) const override {
        const auto& [p, s] = m_origin[segment];
        return m_parts[p]->evaluate(s, t, point, derivative);
    }

    bool bound(const std::size_t segment, const double a, const double b, LC_Interval& x, LC_Interval& y,
               LC_Interval& dx, LC_Interval& dy) const override {
        const auto& [p, s] = m_origin[segment];
        return m_parts[p]->bound(s, a, b, x, y, dx, dy);
    }

private:
    std::vector<const LC_ParametricCurves*> m_parts;
    std::vector<std::pair<std::size_t, std::size_t>> m_links;
    std::vector<size_t> m_offsets;
    std::vector<LC_ParametricSegment> m_segments;
    std::vector<std::pair<size_t, size_t>> m_origin;
    size_t m_branches{0};
};

} // namespace LC_CurveOffsetInternal

#endif
