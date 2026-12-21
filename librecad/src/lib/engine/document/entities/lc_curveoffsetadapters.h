/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef LC_CURVEOFFSETADAPTERS_H
#define LC_CURVEOFFSETADAPTERS_H

// The offset engine's view of a source curve; shared by the lc_curveoffset*.cpp files only.

#include <cmath>
#include <cstddef>
#include <limits>
#include <memory>
#include <vector>

#include "lc_curvejet.h"
#include "lc_offsetresultcheck.h"
#include "rs_vector.h"

class RS_Entity;

namespace LC_CurveOffsetInternal {

inline constexpr double g_eps = std::numeric_limits<double>::epsilon();

inline bool isFinite(const RS_Vector& v) {
    return v.valid && std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

inline double cross(const RS_Vector& a, const RS_Vector& b) {
    return a.x * b.y - a.y * b.x;
}

inline double dot(const RS_Vector& a, const RS_Vector& b) {
    return a.x * b.x + a.y * b.y;
}

/** The angle between two directions, in [0, pi]. */
inline double angleBetweenVectors(const RS_Vector& a, const RS_Vector& b) {
    return std::atan2(std::abs(cross(a, b)), dot(a, b));
}

// ---------------------------------------------------------------------------
// Source adapters: the one interface the engine reads a curve through. An
// adapter lives only for one request and holds the entity by reference; no
// result keeps it.
// ---------------------------------------------------------------------------
class OffsetSource {
public:
    virtual ~OffsetSource() = default;
    virtual bool closed() const = 0;
    /** The domain is [front, back]; the curve is smooth between consecutive values. */
    virtual const std::vector<double>& breaks() const = 0;
    virtual bool jet(double t, LC_CurveEvaluationSide side, LC_CurveJet& out) const = 0;
    /** Conservative bounds over [a, b], inside one span; see boundJetWithProducts(). */
    virtual bool boundJet(double a, double b, LC_CurveJetBounds& out) const = 0;
    /**
     * boundJet() with the curve's enclosures of |C'|^2 and C' x C'' from the
     * products' Bezier coefficients, where it has them; the entities'
     * adapters leave those out of boundJet(). Only next to a vanishing tangent
     * do the components fail to resolve the curvature's sign; elsewhere the
     * products change which near-tangent contacts the intersection query
     * resolves, and so how a regular source is trimmed, without proving
     * anything the components cannot.
     */
    virtual bool boundJetWithProducts(const double a, const double b, LC_CurveJetBounds& out) const {
        return boundJet(a, b, out);
    }
    virtual bool boundJetForCusp(const double a, const double b, [[maybe_unused]] const double signedDistance,
                                 LC_CurveJetBounds& out) const {
        return boundJetWithProducts(a, b, out);
    }
    /** Points whose convex hull contains the curve. */
    virtual const std::vector<RS_Vector>& hull() const = 0;
    /** True, with its ends, when the curve is exactly one straight segment. */
    virtual bool straightSegment(RS_Vector& start, RS_Vector& end) const = 0;
    /**
     * True when every span is a polynomial of degree at most 3, so that its
     * cubic Bezier net follows from the jets at its ends.
     */
    virtual bool cubicSpans() const {
        return false;
    }
    /** True when cusp bounds can use the rational-spline polynomial certificates. */
    virtual bool rationalCuspRootBounds() const {
        return false;
    }
    /** True when the spline has a C2-continuous join at this interior knot. */
    virtual bool smoothCuspKnot([[maybe_unused]] const double knot) const {
        return false;
    }
    /**
     * True when nothing of the curve is left at @p signedDistance (positive to
     * its left), to within @p band: a closed curve shrunk by its inradius or
     * more. Known in closed form only for some curves; false where it is not.
     */
    virtual bool shrinksAway([[maybe_unused]] const double signedDistance, [[maybe_unused]] const double band) const {
        return false;
    }
};

/** cos over [a, b], rounded outward. */
LC_Interval boundCos(double a, double b);

class PolylineOffsetSource {
public:
    virtual ~PolylineOffsetSource() = default;
    virtual bool straightSpan(std::size_t span) const = 0;
    virtual bool straightVertices(std::vector<RS_Vector>& vertices) const = 0;
    virtual bool circularOffsetSpan(double a, double b, double signedDistance,
                                    LC_OffsetSegment& segment) const = 0;
    virtual bool hasCircularSegment() const = 0;
};

/** The adapter for one source entity, or null when the engine does not offset it. */
std::unique_ptr<OffsetSource> makeSource(const RS_Entity& entity);
/** The source's polyline view when it is a polyline adapter, else null. */
const PolylineOffsetSource* asPolylineSource(const OffsetSource& source);

} // namespace LC_CurveOffsetInternal

#endif
