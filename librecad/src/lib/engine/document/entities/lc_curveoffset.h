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

#ifndef LC_CURVEOFFSET_H
#define LC_CURVEOFFSET_H

#include <array>
#include <cstddef>
#include <limits>
#include <memory>
#include <vector>

#include "lc_offsetoutputbudget.h"
#include "lc_parametriccurveintersection.h"
#include "rs_entity.h"
#include "rs_vector.h"

/**
 * Offsets of RS_Spline, LC_SplinePoints (LC_Parabola among them), bounded
 * LC_Hyperbola and RS_Ellipse curves, whole ellipses and elliptic arcs.
 *
 * The offset of a curve C at signed distance d is Q(t) = C(t) + d N(t), with the
 * left unit normal N = (-C'y, C'x) / |C'|: a positive d lies to the left of the
 * curve's direction. Q is not a spline of the same kind, so the engine
 * approximates it by cubic Bezier pieces that keep their source parameter
 * interval (a branch), and checks each piece against Q itself.
 *
 * Direct mode returns the whole oriented offset. It
 * requires a nonzero source tangent and 1 - d * kappa away from zero, both
 * proved with interval bounds everywhere except at cusps and stalls. A cusp is
 * an isolated root where 1 - d * kappa changes sign, inside a span or across a
 * join; the offset turns back there, which ends one branch and starts the
 * next. A stall is a stretch over which the offset moves less than the merge
 * tolerance without turning back: 1 - d * kappa touches zero, where the
 * distance equals a radius of curvature, or two cusps lie closer than that.
 * A stall is not fitted; the pieces on either side meet. Any other root fails
 * the request. At a tangent break of the source, a kink, the offset rounds a
 * corner that turns away from it by an arc of radius |d| about the kink; where
 * the corner turns towards it, the offsets of its two sides overlap, and the
 * branch of each ends there (LC_OffsetBranchEnd::Kink). Direct mode does not
 * remove loops or self-intersections, and its error check is sampled
 * evidence, never a proof of the maximum deviation.
 *
 * Every mode first cuts out where the source stands still, as at repeated
 * control points: a span over which it does not move, and about each point
 * where its tangent vanishes, the stretch over which it moves less than a
 * sixteenth of the merge tolerance. Its two sides then meet as at a join:
 * smoothly where the tangent tends to the same direction from both sides, so
 * that the offset runs through the point along the limit's normal, and at a
 * corner, rounded or overlapping as above, where it does not (a cusp of the
 * source is a half turn). No piece's provenance lies inside a cut, and a
 * piece next to one starts or ends where the cut does.
 *
 * Trimmed mode, the drawing tools' mode (makeOffsetOptions()), removes from
 * the noded Direct offset the parts provably nearer to the source than the
 * distance, using the tolerance budget and transverse-crossing witnesses,
 * and fails where it cannot decide. It may leave nothing: Ok with no branches.
 *
 * RegionBoundary mode, programmatic only, takes the region a closed source
 * encloses under the fill rule and returns the boundary of that region grown
 * or shrunk by the disk of the distance, as closed branches with the result on
 * their left. A direction point outside the region grows it and one inside
 * shrinks it; LC_CurveOffsetSide::Right grows and Left shrinks. The branch
 * pieces are offsets of the region's boundary and, at its corners, arcs of
 * the circles about them (LC_OffsetBranchProvenance::arcCentre).
 */

enum class LC_CurveOffsetStatus {
    Ok,
    /** Options, budget or request not filled by a factory, or a mode not implemented. */
    InvalidRequest,
    InvalidSource,
    UnsupportedNonPlanar,
    InvalidDistance,
    UnsupportedClosedResult,
    AmbiguousSide,
    /**
     * The source has no direction to offset along: it stands still
     * throughout, or its tangent vanishes and has not recovered by the end of
     * the stretch that may be cut out about the point (see above).
     */
    UndefinedTangent,
    DiscontinuousNormal,
    SingularOffset,
    AmbiguousRegularity,
    AmbiguousTopology,
    FitFailed,
    ToleranceNotMet,
    LimitExceeded
};

enum class LC_CurveOffsetMode {
    Direct,
    Trimmed,
    RegionBoundary
};

enum class LC_CurveFillRule {
    NonZero,
    EvenOdd
};

enum class LC_CurveOffsetSide {
    /** The side the request's direction point lies on. */
    FromDirectionPoint,
    Left,
    Right
};

enum class LC_OffsetValidationLevel {
    None,
    /** Checked at sample points: evidence, not a bound between them. */
    SampledBidirectional,
    IntervalCertified
};

/**
 * Tolerances, all world lengths except parameter. The defaults are NaN, so an
 * options object that was not filled by a factory fails validation.
 */
struct LC_CurveOffsetTolerances {
    /** The geometric tolerance asked for: the sum of the three budgets below. */
    double requestedGeometry{std::numeric_limits<double>::quiet_NaN()};
    double evaluation{std::numeric_limits<double>::quiet_NaN()};
    /** The share a fitted piece may deviate from the exact offset. */
    double fit{std::numeric_limits<double>::quiet_NaN()};
    /** The share spent pinning neighbouring pieces to a shared point. */
    double nodeMerge{std::numeric_limits<double>::quiet_NaN()};
    /** Parameter resolution for bisection and Newton steps; not a geometric claim. */
    double parameter{std::numeric_limits<double>::quiet_NaN()};
    double rootResidual{std::numeric_limits<double>::quiet_NaN()};
    /** A direction point closer to the curve than this has no side. */
    double classification{std::numeric_limits<double>::quiet_NaN()};
};

struct LC_CurveOffsetRequest {
    /** Used only with LC_CurveOffsetSide::FromDirectionPoint. */
    RS_Vector directionPoint{false};
    double distanceMagnitude{std::numeric_limits<double>::quiet_NaN()};
    LC_CurveOffsetSide side{LC_CurveOffsetSide::FromDirectionPoint};
};

struct LC_CurveOffsetOptions {
    LC_CurveOffsetMode mode{LC_CurveOffsetMode::Direct};
    LC_CurveFillRule fillRule{LC_CurveFillRule::NonZero};
    LC_CurveOffsetTolerances tolerance{};
    /** Tangent angle a fitted piece may deviate by, in radians; refinement only. */
    double angleTolerance{std::numeric_limits<double>::quiet_NaN()};
    unsigned maxSubdivisionDepth{0};
    /** Exact offset evaluations per source. */
    std::size_t maxSamples{0};
    std::size_t maxOutputBranches{0};
    /** Box pairs per intersection query, including its node matching and region assembly comparisons. */
    std::size_t maxIntersectionPairs{0};
    std::size_t maxDistanceMapBoxes{0};
    /** Per-stage region limit on source fragments, candidate curves, cut occurrences and split edges. */
    std::size_t maxArrangementEdges{0};
    /** Reserved positive limit. RegionBoundary traces cycles without enumerating faces. */
    std::size_t maxArrangementFaces{0};
    /**
     * Topology mode for Direct: find where the offset meets itself and split
     * its pieces there, so every crossing is a shared end of the pieces
     * incident to it. The geometry is the same; only the pieces differ.
     */
    bool nodeIntersections{false};
    /** Rounding already present in polyline vertices before moving to a local frame. */
    double sourceRoundoff{0.0};
};

/** Where a piece came from: an interval of one source span, and the distance. */
struct LC_OffsetBranchProvenance {
    std::size_t sourceSpan{0};
    double sourceT0{0.0};
    double sourceT1{0.0};
    double signedDistance{0.0};
    bool forward{true};
    /**
     * Set only for an arc about a corner of the source, a kink or a vertex of a
     * region boundary: the piece follows the circle of radius |signedDistance|
     * about this point, over the angles sourceT0 to sourceT1 (which may run
     * down), instead of the offset of a source interval.
     */
    RS_Vector arcCentre{false};
    /** Original noded offset branch, retained when Trimmed mode splits or joins branches. */
    std::size_t nodingBranch{std::numeric_limits<std::size_t>::max()};
    /** Source corner parameter for a rounded join arc; NaN for other pieces. */
    double sourceCornerParameter{std::numeric_limits<double>::quiet_NaN()};
};

/**
 * One cubic Bezier piece of an offset branch. Its own parameter u in
 * [localU0, localU1] maps linearly onto [sourceT0, sourceT1].
 */
struct LC_OffsetCubicPiece {
    LC_OffsetBranchProvenance provenance;
    double localU0{0.0};
    double localU1{1.0};
    std::array<RS_Vector, 4> bezier;
};

/** How an end of an open branch meets the rest of the offset. */
enum class LC_OffsetBranchEnd {
    /** A free end: the offset of an open source's end, or where trimming cut it. */
    Free,
    /** The offset turns back into the neighbouring branch, which shares the point. */
    Cusp,
    /**
     * The offset of one side of a corner that turns towards it: the branch
     * runs on past its neighbour, which does not share the point, until
     * trimming cuts both where they cross.
     */
    Kink
};

struct LC_OffsetBranch {
    /**
     * In source parameter order, which for a closed source may wrap past its
     * seam; each piece starts where the previous one ends.
     */
    std::vector<LC_OffsetCubicPiece> cubicPieces;
    /** The last piece ends where the first begins. */
    bool closed{false};
    /** The branch is exactly the straight segment from its start to its end. */
    bool straight{false};
    /**
     * The offset runs against its source here, where 1 - d * kappa < 0: every
     * point of it is nearer to the source than the distance.
     */
    bool reversed{false};
    LC_OffsetBranchEnd startEnd{LC_OffsetBranchEnd::Free};
    LC_OffsetBranchEnd endEnd{LC_OffsetBranchEnd::Free};
};

struct LC_CurveOffsetGeometryResult {
    LC_CurveOffsetStatus status{LC_CurveOffsetStatus::InvalidSource};
    std::vector<LC_OffsetBranch> branches;
    LC_OffsetValidationLevel validationLevel{LC_OffsetValidationLevel::None};
    double maxObservedError{std::numeric_limits<double>::quiet_NaN()};
    double maxCertifiedError{std::numeric_limits<double>::quiet_NaN()};
    /** The signed distance the branches were built for. */
    double signedDistance{std::numeric_limits<double>::quiet_NaN()};
    std::size_t exactSamples{0};
    std::size_t sourceIntersections{0};
    std::size_t offsetIntersections{0};
    std::size_t removedIntervals{0};
    /** Last intersection query, including its bounded work, for failure triage. */
    struct IntersectionDiagnostics {
        enum class Stage { None, OffsetSelfNoding, SourceSelfNoding, TrimBoundary, RegionBoundary, MaterializedOutput };
        struct RegionArrangementWork {
            bool evaluated{false};
            bool exactPrimitiveNoding{false};
            LC_IntersectionWorkStats exact{};
            bool intervalFallback{false};
            LC_IntersectionWorkStats intervalSolver{};
        } regionArrangementWork;
        enum class FailureSite {
            None,
            SourceSideClassification,
            CandidateOffsetGeneration,
            CandidateArrangement,
            CandidateSplit,
            CandidateClassification,
            CycleAssembly
        };
        enum class CycleAssemblyFailure {
            None,
            MultipleContinuations,
            TouchingCycles,
            OpenBoundary
        };
        Stage stage{Stage::None};
        FailureSite failureSite{FailureSite::None};
        CycleAssemblyFailure cycleAssemblyFailure{CycleAssemblyFailure::None};
        // Nearest kept start from an open endpoint; -1 when not applicable.
        double cycleAssemblyEndpointGap{-1.0};
        RS_Vector cycleAssemblyOpenEnd;
        RS_Vector cycleAssemblyNearestStart;
        std::size_t cycleAssemblyOpenSourceSpan{std::numeric_limits<std::size_t>::max()};
        std::size_t cycleAssemblyNearestSourceSpan{std::numeric_limits<std::size_t>::max()};
        LC_IntersectionStatus status{LC_IntersectionStatus::Ok};
        LC_IntersectionWorkStats work{};
        bool hasFailureDomain{false};
        LC_IntersectionDomain failureDomain{};
        unsigned failureDepth{0};
        /** Node matching and region duplicate/successor scans share maxIntersectionPairs with work.totalBoxPairs. */
        std::size_t nodeMatchComparisons{0};
    } intersectionDiagnostics;
    /**
     * With nodeIntersections: where the exact offset meets itself, by branch and
     * source parameter; each is a shared end of the pieces incident to it.
     */
    std::vector<LC_ParametricIntersection> intersections;
};

enum class LC_CurveOffsetCuspFailureStage {
    None,
    CuspCandidateLimit,
    CuspBisection,
    SpeedUnproved,
    UnresolvedRunBudget,
    SeamRunBudget,
    RunResolution,
    IsolationWorkLimit
};

struct LC_CurveOffsetTinyReversalCollapse {
    double sourceT0{std::numeric_limits<double>::quiet_NaN()};
    double sourceT1{std::numeric_limits<double>::quiet_NaN()};
    double extent{std::numeric_limits<double>::quiet_NaN()};
    RS_Vector startPoint;
    RS_Vector endPoint;
    RS_Vector replacementPoint;
    bool boundedByCusps{false};
};

enum class LC_CurveOffsetCuspCandidateKind {
    CertifiedUniqueBracket, ///< interval/root-count bounds prove one simple root in the box
    SampledSignChange,      ///< a sampled sign change was bisected; uniqueness is unproved
    ExactSample             ///< floating evaluation hit zero; this alone is not a proof
};

/** Test-only bracket and source-span provenance for one isolated cusp candidate. */
struct LC_CurveOffsetCuspCandidateBox {
    /** Index into the source's unique break parameters, or max() if the box crosses a span. */
    std::size_t span{std::numeric_limits<std::size_t>::max()};
    double t0{std::numeric_limits<double>::quiet_NaN()};
    double t1{std::numeric_limits<double>::quiet_NaN()};
    double parameter{std::numeric_limits<double>::quiet_NaN()};
    LC_CurveOffsetCuspCandidateKind kind{LC_CurveOffsetCuspCandidateKind::ExactSample};
};

/** One-sided floating-point evidence for a closed boundary not owned by a cusp/stall event. */
struct LC_CurveOffsetUnclassifiedBoundary {
    double parameter{std::numeric_limits<double>::quiet_NaN()};
    double leftFactor{std::numeric_limits<double>::quiet_NaN()};
    double rightFactor{std::numeric_limits<double>::quiet_NaN()};
    double leftRoundoffBound{std::numeric_limits<double>::quiet_NaN()};
    double rightRoundoffBound{std::numeric_limits<double>::quiet_NaN()};
};

/** Test-only snapshot of cusp-isolation progress; candidates may be partial on failure. */
struct LC_CurveOffsetCuspIsolationDiagnostics {
    LC_CurveOffsetStatus status{LC_CurveOffsetStatus::InvalidSource};
    std::vector<double> candidateParameters;
    std::vector<LC_CurveOffsetCuspCandidateBox> candidateBoxes;
    std::vector<std::pair<double, double>> stallIntervals;
    /** Closed-source boundaries numerically near zero but not owned by a candidate or stall. */
    std::vector<LC_CurveOffsetUnclassifiedBoundary> unclassifiedBoundaries;
    std::vector<LC_CurveOffsetTinyReversalCollapse> collapsedTinyReversals;
    std::size_t spansVisited{0};
    std::size_t isolationBoxesVisited{0};
    std::size_t failureSpan{std::numeric_limits<std::size_t>::max()};
    double failureT0{std::numeric_limits<double>::quiet_NaN()};
    double failureT1{std::numeric_limits<double>::quiet_NaN()};
    LC_CurveOffsetCuspFailureStage failureStage{LC_CurveOffsetCuspFailureStage::None};
    std::size_t failingRunBoxes{0};
    std::size_t failingRunSignChanges{0};
    double failingRunExtent{std::numeric_limits<double>::quiet_NaN()};
    bool failingRunObserved{false};
    bool complete{false};
};

/** Fresh output entities, owned here until the caller releases them. Move-only. */
struct LC_CurveOffsetMaterializationResult {
    LC_CurveOffsetStatus status{LC_CurveOffsetStatus::InvalidSource};
    std::vector<std::unique_ptr<RS_Entity>> entities;
    LC_OffsetOutputUsage usage{};
    LC_OffsetValidationLevel validationLevel{LC_OffsetValidationLevel::None};
    double maxObservedError{std::numeric_limits<double>::quiet_NaN()};
    double maxCertifiedError{std::numeric_limits<double>::quiet_NaN()};
    /** Producer/materializer sample-budget demand, including a refused unit at exhaustion. */
    std::size_t sampleUnits{0};
    /** Completed fitted pieces, constructed roots, and bounded observed leaves, even on failure. */
    LC_OffsetOutputUsage attemptedOutputUsage{};
    bool attemptedDeepCountComplete = true;
    LC_CurveOffsetGeometryResult::IntersectionDiagnostics intersectionDiagnostics;
};

/**
 * The side of a source a direction point selects, computed once and reused for
 * every copy distance of a multi-copy offset.
 */
struct LC_OffsetSideResolution {
    LC_CurveOffsetStatus status{LC_CurveOffsetStatus::InvalidSource};
    /** Left or Right when status is Ok. */
    LC_CurveOffsetSide side{LC_CurveOffsetSide::FromDirectionPoint};
    /** Nearest parameters for curve picks. Empty for region picks. */
    std::vector<double> occurrences;
    /** Nearest distance for successful curve picks. NaN for region picks. */
    double distance{std::numeric_limits<double>::quiet_NaN()};
};

namespace LC_CurveOffset {

/**
 * Relative geometric tolerance used when the caller gives none: a fraction of
 * the larger of the source's extent and the offset distance.
 */
inline constexpr double kDefaultRelativeOffsetTolerance = 1e-6;
/**
 * The relative tolerance of an RS_Ellipse's offset when the caller gives
 * none. The default made more than twice the handles of the spline through
 * points the old sampler made, to 1e-3 of the major radius, which this is
 * still several times tighter than.
 */
inline constexpr double kEllipseRelativeOffsetTolerance = 1e-4;
inline constexpr double kDefaultOffsetAngleTolerance = 1e-3;
inline constexpr unsigned kDefaultMaxSubdivisionDepth = 20;
inline constexpr std::size_t kDefaultMaxSamples = 65536;
inline constexpr std::size_t kDefaultMaxOutputBranches = 256;
inline constexpr std::size_t kDefaultMaxIntersectionPairs = std::size_t{1} << 20;

/** Whether the drawing tools offset the entity with the engine: an RS_Spline,
 *  an LC_SplinePoints, an LC_Hyperbola or an RS_Ellipse, subclasses included
 *  (an unbounded hyperbola is then refused as a source). */
bool isSupportedSource(const RS_Entity& source);

double relativeOffsetTolerance(const RS_Entity& source);
/** Geometry tolerance, or NaN on invalid input. @p scaleTolerance receives
 * the scale-relative threshold before the fitting tolerance is capped. */
double toleranceFor(const RS_Entity& source, double distanceMagnitude, double relativeFactor,
                    double* scaleTolerance = nullptr);

/**
 * Direct-mode options with tolerances derived from the source's scale and the
 * distance. @p requestedTolerance, if positive, replaces the default relative
 * tolerance. Left unfilled (and so rejected by the engine) when the source or
 * distance has no finite scale.
 */
LC_CurveOffsetOptions makeDirectOptions(const RS_Entity& source, double distanceMagnitude,
                                        double requestedTolerance = 0.0);

/**
 * The options the drawing tools offset with: makeDirectOptions() in Trimmed
 * mode, so that what lies nearer to the source than the distance (the loop
 * past a tight bend, the overlap at an inward corner) is cut away, as the
 * trimmed offset of connected segments is.
 */
LC_CurveOffsetOptions makeOffsetOptions(const RS_Entity& source, double distanceMagnitude,
                                        double requestedTolerance = 0.0);

LC_CurveOffsetRequest makeDirectionRequest(const RS_Vector& directionPoint, double distanceMagnitude);
LC_CurveOffsetRequest makeSideRequest(LC_CurveOffsetSide side, double distanceMagnitude);

inline LC_OffsetSourceBudget makeDirectSourceBudget() {
    return makeDefaultOffsetSourceBudget();
}

/**
 * The side of @p source that @p directionPoint lies on, from the source
 * parameters nearest to it. AmbiguousSide if the point is on the curve or
 * equally near occurrences disagree. For RegionBoundary use resolveRegionSide.
 */
LC_OffsetSideResolution resolveSide(const RS_Entity& source, const RS_Vector& directionPoint,
                                    const LC_CurveOffsetOptions& options);

/**
 * Classify a RegionBoundary direction request at the first copy's magnitude.
 * Reuse Left (filled, shrink) or Right (unfilled, grow) for every copy.
 * Only a pick within boundary tolerance retries with a valid fallback.
 */
LC_OffsetSideResolution resolveRegionSide(const RS_Entity& source, const LC_CurveOffsetRequest& request,
                                          const LC_CurveOffsetOptions& options,
                                          const RS_Vector& fallback = RS_Vector{false});

/**
 * The Direct offset of @p source as cubic Bezier branches; no entity is made.
 * Stops with LimitExceeded before exceeding @p budget's cubic pieces.
 */
LC_CurveOffsetGeometryResult buildDirectBranches(const RS_Entity& source, const LC_CurveOffsetRequest& request,
                                                 const LC_CurveOffsetOptions& options,
                                                 const LC_OffsetSourceBudget& budget,
                                                 LC_CurveOffsetCuspIsolationDiagnostics* cuspDiagnostics = nullptr);

/**
 * Fresh, parentless entities for @p geometry, a successful result of
 * buildDirectBranches() (or of a trimmed build) for the same source and
 * options: one entity per branch. That is an RS_Line for a single straight
 * piece, a degree-1 RS_Spline through the corners of an all-straight branch,
 * and otherwise a clamped cubic RS_Spline whose knots are the integers, each of
 * multiplicity 3, so span i holds piece i exactly. A closed branch is an open
 * spline whose ends meet, starting inside a piece rather than at a corner. The
 * entities copy only the source's pen and layer. Each piece is compared with
 * the exact offset once more at parameters the fitter never used and from both
 * sides: paired at the same source parameter, and from the piece back to the
 * nearest offset point. A piece that fails is split and refitted in a local
 * copy; @p geometry is not changed. Output is counted against @p budget as it is
 * made. On any failure no entity is returned.
 */
LC_CurveOffsetMaterializationResult materializeBranches(const RS_Entity& source,
                                                        const LC_CurveOffsetGeometryResult& geometry,
                                                        const LC_CurveOffsetOptions& options,
                                                        const LC_OffsetSourceBudget& budget);

/**
 * Removes the reversed branches of @p branches too small to keep: a
 * swallowtail between two cusps within twice @p merge, whose neighbours then
 * meet at its middle and run on as one branch, or a tail whose only cusp is
 * at one end, within @p merge, which its neighbour then absorbs. The chain of
 * a closed source is a ring, so a branch at either end of the vector takes
 * its neighbour across the seam. Exposed for the tests: an offset request
 * cannot put a chosen branch at a chosen place in the ring.
 */
void collapseTinyReversals(std::vector<LC_OffsetBranch>& branches, double merge,
                           std::vector<LC_CurveOffsetTinyReversalCollapse>* diagnostics = nullptr);

/**
 * RS_Entity::createOffset() for splines: the Trimmed offset (makeOffsetOptions())
 * through @p coord at |@p distance| with default limits. The entities are
 * released only when the whole result is valid; a failure, and an offset
 * trimmed away entirely, give an empty vector. Callers that must tell those
 * apart use createEntities(). With @p editable, retain the typed source of a
 * single spline or line. Other results keep their ordinary geometry.
 */
std::vector<RS_Entity*> createLegacyOffset(const RS_Entity& source, const RS_Vector& coord, double distance,
                                            bool editable = false);

/**
 * createLegacyOffset() with the limits a hover preview can afford: an eighth
 * of the samples, intersection pairs and output pieces, as
 * LC_OffsetBatchLimits::preview() gives Modify > Offset. A preview is redrawn
 * for every mouse position, and the drawing tools ask for several offsets at
 * once, so the full limits are a cost the pointer cannot carry.
 */
std::vector<RS_Entity*> createPreviewOffset(const RS_Entity& source, const RS_Vector& coord, double distance);

/** buildDirectBranches(), then materializeBranches(): the programmatic entry point. */
LC_CurveOffsetMaterializationResult createEntities(const RS_Entity& source, const LC_CurveOffsetRequest& request,
                                                   const LC_CurveOffsetOptions& options,
                                                   const LC_OffsetSourceBudget& budget);

} // namespace LC_CurveOffset

#endif
