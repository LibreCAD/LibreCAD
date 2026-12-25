/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Offsets of an LC_SplinePoints: whole splines, cut quadratic pieces and both sides.

#include "lc_splinepointsdetail.h"
#include "lc_splinepoints.h"
#include <algorithm>
#include <array>
#include <cfenv>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <new>
#include <stdexcept>
#include <typeinfo>
#include <boost/multiprecision/cpp_int.hpp>
#include <boost/multiprecision/cpp_bin_float.hpp>
#include <QPainterPath>
#include "lc_curveoffset.h"
#include "lc_splinemidpoint.h"

using namespace LC_SplinePointsDetail;

namespace {

    using LC_SplineMidpoint::midpoint;

    RS_Vector getQuadDir(const RS_Vector& x1, const RS_Vector& c1, const RS_Vector& x2, const double dt) {
        const RS_Vector vStart = c1 - x1;
        const RS_Vector vEnd = x2 - c1;
        RS_Vector vRes(false);

        double dDist = (vEnd - vStart).squared();
        if (dDist > RS_TOLERANCE2) {
            vRes = vStart * (1.0 - dt) + vEnd * dt;
            dDist = vRes.magnitude();
            if (dDist < RS_TOLERANCE) {
                return RS_Vector(false);
            }

            return vRes / dDist;
        }

        dDist = (x2 - x1).magnitude();
        if (dDist > RS_TOLERANCE) {
            return (x2 - x1) / dDist;
        }

        return vRes;
    }

    bool appendOffsetSample(LC_SplinePointsData& output, const RS_Vector& point,
                            const RS_Vector& tangent, double distance) {
        if (!tangent.valid) return false; // skipping the sample would change the shape silently
        output.splinePoints.emplace_back(point.x - distance * tangent.y, point.y + distance * tangent.x);
        return true;
    }

} // namespace

LC_SplinePointsData gddLineOffset(const RS_Vector& vx1, const RS_Vector& vx2, const double distance) {
    LC_SplinePointsData ret(false, false);

    double dDist = (vx2 - vx1).magnitude();

    if (dDist < RS_TOLERANCE) {
        return ret;
    }

    dDist = distance / dDist;

    ret.splinePoints.emplace_back(vx1.x - dDist * (vx2.y - vx1.y), vx1.y + dDist * (vx2.x - vx1.x));
    ret.splinePoints.emplace_back(vx2.x - dDist * (vx2.y - vx1.y), vx2.y + dDist * (vx2.x - vx1.x));
    return ret;
}

bool LC_SplinePoints::offsetCut(const double dDist) {
    const size_t n = m_data.controlPoints.size();
    RS_Vector vStart(false), vEnd(false), vControl(false);
    RS_Vector vPoint(false);
    LC_SplinePointsData spd(m_data.closed, false);

    if (m_data.closed) {
        if (n < 3) {
            return false;
        }

        vStart = midpoint(m_data.controlPoints.at(n - 1), m_data.controlPoints.at(0));
        vControl = m_data.controlPoints.at(0);
        vEnd = midpoint(m_data.controlPoints.at(0), m_data.controlPoints.at(1));

        vPoint = getQuadAtPoint(vStart, vControl, vEnd, 0.5);
        if (!appendOffsetSample(spd, vPoint, getQuadDir(vStart, vControl, vEnd, 0.5), dDist)) return false;

        for (size_t i = 1; i < n - 1; i++) {
            vStart = midpoint(m_data.controlPoints.at(i - 1), m_data.controlPoints.at(i));
            vControl = m_data.controlPoints.at(i);
            vEnd = midpoint(m_data.controlPoints.at(i), m_data.controlPoints.at(i + 1));

            vPoint = getQuadAtPoint(vStart, vControl, vEnd, 0.5);
            if (!appendOffsetSample(spd, vPoint, getQuadDir(vStart, vControl, vEnd, 0.5), dDist)) return false;
        }

        vPoint = getQuadAtPoint(vStart, vControl, vEnd, 0.5);
        if (!appendOffsetSample(spd, vPoint, getQuadDir(vStart, vControl, vEnd, 0.5), dDist)) return false;
    }
    else {
        vStart = m_data.controlPoints.at(0);
        vEnd = m_data.controlPoints.at(1);

        if (n < 3) {
            spd = gddLineOffset(vStart, vEnd, dDist);
            bool bRes = spd.splinePoints.size() > 0;
            if (bRes) {
                m_data = spd;
                update();
                m_data.cut = true;
            }
            return bRes;
        }

        vControl = vEnd;
        vEnd = m_data.controlPoints.at(2);
        if (n < 4) {
            if (!appendOffsetSample(spd, vStart, getQuadDir(vStart, vControl, vEnd, 0.0), dDist)) return false;

            vPoint = getQuadAtPoint(vStart, vControl, vEnd, 0.5);
            if (!appendOffsetSample(spd, vPoint, getQuadDir(vStart, vControl, vEnd, 0.5), dDist)) return false;

            if (!appendOffsetSample(spd, vEnd, getQuadDir(vStart, vControl, vEnd, 1.0), dDist)) return false;

            m_data = spd;
            update();
            m_data.cut = true;
            return true;
        }

        vEnd = midpoint(m_data.controlPoints.at(1), m_data.controlPoints.at(2));

        if (!appendOffsetSample(spd, vStart, getQuadDir(vStart, vControl, vEnd, 0.0), dDist)) return false;

        vPoint = getQuadAtPoint(vStart, vControl, vEnd, 0.5);
        if (!appendOffsetSample(spd, vPoint, getQuadDir(vStart, vControl, vEnd, 0.5), dDist)) return false;

        for (size_t i = 2; i < n - 2; i++) {
            vStart = vEnd;
            vControl = m_data.controlPoints.at(i);
            vEnd = midpoint(m_data.controlPoints.at(i), m_data.controlPoints.at(i + 1));

            vPoint = getQuadAtPoint(vStart, vControl, vEnd, 0.5);
            if (!appendOffsetSample(spd, vPoint, getQuadDir(vStart, vControl, vEnd, 0.5), dDist)) return false;
        }

        vStart = vEnd;
        vControl = m_data.controlPoints.at(n - 2);
        vEnd = m_data.controlPoints.at(n - 1);

        vPoint = getQuadAtPoint(vStart, vControl, vEnd, 0.5);
        if (!appendOffsetSample(spd, vPoint, getQuadDir(vStart, vControl, vEnd, 0.5), dDist)) return false;

        if (!appendOffsetSample(spd, vEnd, getQuadDir(vStart, vControl, vEnd, 1.0), dDist)) return false;
    }
    m_data = spd;
    update();
    m_data.cut = true;
    return true;
}

bool LC_SplinePoints::offsetSpline(const double dDist) {
    const size_t iPoints = m_data.splinePoints.size();
    const size_t n = m_data.controlPoints.size();
    double dt;
    RS_Vector vStart(false), vEnd(false), vControl(false);
    RS_Vector vPoint(false);
    LC_SplinePointsData spd(m_data.closed, m_data.cut);

    double dl1, dl2;

    if (m_data.closed) {
        if (n < 3) {
            return false;
        }

        vPoint = m_data.splinePoints.at(0);

        dl1 = (m_data.splinePoints.at(iPoints - 1) - vPoint).magnitude();
        dl2 = (m_data.splinePoints.at(1) - vPoint).magnitude();
        dt = dl1 / (dl1 + dl2);

        vStart = midpoint(m_data.controlPoints.at(n - 1), m_data.controlPoints.at(0));
        vControl = m_data.controlPoints.at(0);
        vEnd = midpoint(m_data.controlPoints.at(0), m_data.controlPoints.at(1));

        if (!appendOffsetSample(spd, vPoint, getQuadDir(vStart, vControl, vEnd, dt), dDist)) return false;

        for (size_t i = 1; i < n - 1; i++) {
            vPoint = m_data.splinePoints.at(i);

            dl1 = dl2;
            dl2 = (m_data.splinePoints.at(i + 1) - vPoint).magnitude();
            dt = dl1 / (dl1 + dl2);

            vStart = midpoint(m_data.controlPoints.at(i - 1), m_data.controlPoints.at(i));
            vControl = m_data.controlPoints.at(i);
            vEnd = midpoint(m_data.controlPoints.at(i), m_data.controlPoints.at(i + 1));

            if (!appendOffsetSample(spd, vPoint, getQuadDir(vStart, vControl, vEnd, dt), dDist)) return false;
        }

        vPoint = m_data.splinePoints.at(iPoints - 1);
        dl1 = (vPoint - m_data.splinePoints.at(iPoints - 2)).magnitude();
        dl2 = (vPoint - m_data.splinePoints.at(0)).magnitude();
        dt = dl1 / (dl1 + dl2);

        if (!appendOffsetSample(spd, vPoint, getQuadDir(vStart, vControl, vEnd, dt), dDist)) return false;
    }
    else {
        vStart = m_data.controlPoints.at(0);
        vEnd = m_data.controlPoints.at(1);

        if (n < 3) {
            spd = gddLineOffset(vStart, vEnd, dDist);
            bool bRes = !spd.splinePoints.empty();
            if (bRes) {
                m_data = spd;
            }
            return bRes;
        }

        vPoint = m_data.splinePoints.at(1);

        vControl = vEnd;
        vEnd = m_data.controlPoints.at(2);
        if (n < 4) {
            dl1 = (vPoint - vStart).magnitude();
            dl2 = (vEnd - vPoint).magnitude();
            dt = dl1 / (dl1 + dl2);

            if (!appendOffsetSample(spd, vStart, getQuadDir(vStart, vControl, vEnd, 0.0), dDist)) return false;

            if (!appendOffsetSample(spd, vPoint, getQuadDir(vStart, vControl, vEnd, dt), dDist)) return false;

            if (!appendOffsetSample(spd, vEnd, getQuadDir(vStart, vControl, vEnd, 1.0), dDist)) return false;

            m_data = spd;
            return true;
        }

        vEnd = midpoint(m_data.controlPoints.at(1), m_data.controlPoints.at(2));

        if (!appendOffsetSample(spd, vStart, getQuadDir(vStart, vControl, vEnd, 0.0), dDist)) return false;

        dl1 = (vPoint - m_data.splinePoints.at(0)).magnitude();
        dl2 = (m_data.splinePoints.at(2) - vPoint).magnitude();
        dt = dl1 / (dl1 + dl2 / 2.0);

        if (!appendOffsetSample(spd, vPoint, getQuadDir(vStart, vControl, vEnd, dt), dDist)) return false;

        for (size_t i = 2; i < n - 2; i++) {
            vPoint = m_data.splinePoints.at(i);

            dl1 = dl2;
            dl2 = (m_data.splinePoints.at(i + 1) - vPoint).magnitude();
            dt = dl1 / (dl1 + dl2);

            vStart = vEnd;
            vControl = m_data.controlPoints.at(i);
            vEnd = midpoint(m_data.controlPoints.at(i), m_data.controlPoints.at(i + 1));

            if (!appendOffsetSample(spd, vPoint, getQuadDir(vStart, vControl, vEnd, dt), dDist)) return false;
        }

        vPoint = m_data.splinePoints.at(n - 2);

        dl1 = dl2;
        dl2 = (vPoint - m_data.splinePoints.at(n - 1)).magnitude();
        dt = dl1 / (dl1 + 2.0 * dl2);

        vStart = vEnd;
        vControl = m_data.controlPoints.at(n - 2);
        vEnd = m_data.controlPoints.at(n - 1);

        if (!appendOffsetSample(spd, vPoint, getQuadDir(vStart, vControl, vEnd, dt), dDist)) return false;

        if (!appendOffsetSample(spd, vEnd, getQuadDir(vStart, vControl, vEnd, 1.0), dDist)) return false;
    }
    m_data = spd;
    return true;
}

bool LC_SplinePoints::offset(const RS_Vector& coord, const double distance) {
    // A same-type offset kept for compatibility; general offsets, which may
    // change type or have several pieces, come from createOffset(). A failure
    // leaves this spline exactly as it was.
    if (m_data.controlPoints.size() < 2 || (!m_data.cut && m_data.splinePoints.size() < 2)) {
        return false;
    }

    double dt;
    const int iQuad = getNearestQuad(coord, nullptr, &dt);
    if (iQuad < 0) {
        return false;
    }

    RS_Vector vStart(false), vEnd(false), vControl(false);
    RS_Vector vPoint(false), vTan(false);

    // getQuadPoints() returns the number of points it set: 3 for a quadratic, 2
    // for a line segment, which has no control point.
    const int iPts = getQuadPoints(iQuad, &vStart, &vControl, &vEnd);
    if (iPts > 2) {
        vPoint = getQuadAtPoint(vStart, vControl, vEnd, dt);
        vTan = getQuadDirAtPoint(vStart, vControl, vEnd, dt);
    }
    else if (iPts == 2) {
        vPoint = vStart * (1.0 - dt) + vEnd * dt;
        vTan = vEnd - vStart;
    }
    else {
        return false;
    }

    double dDist = distance;
    if ((coord.x - vPoint.x) * vTan.y - (coord.y - vPoint.y) * vTan.x > 0) {
        dDist *= -1.0;
    }

    const LC_SplinePointsData saved = m_data;
    const bool done = m_data.cut ? offsetCut(dDist) : offsetSpline(dDist);
    if (!done) {
        m_data = saved;
        return false;
    }
    if (!m_data.cut) {
        // offsetSpline() keeps only the spline points: rebuild the control points, borders and length
        update();
    }
    return true;
}

std::vector<RS_Entity*> LC_SplinePoints::createOffset(const RS_Vector& coord, const double& distance) const {
    return LC_CurveOffset::createLegacyOffset(*this, coord, distance, true);
}

std::vector<RS_Entity*> LC_SplinePoints::offsetTwoSides(const double distance) const {
    // Both sides from the offset engine; neither is returned unless both succeed.
    // Direct, not trimmed: the tangent-circle construction needs every centre
    // at the distance along a normal, including those of circles that touch
    // the curve at one point and cross it elsewhere.
    const double magnitude = std::abs(distance);
    const LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(*this, magnitude);
    const LC_OffsetSourceBudget budget = LC_CurveOffset::makeDirectSourceBudget();
    LC_CurveOffsetMaterializationResult left = LC_CurveOffset::createEntities(
        *this, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, magnitude), options, budget);
    if (left.status != LC_CurveOffsetStatus::Ok) {
        return {};
    }
    LC_CurveOffsetMaterializationResult right = LC_CurveOffset::createEntities(
        *this, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Right, magnitude), options, budget);
    if (right.status != LC_CurveOffsetStatus::Ok) {
        return {};
    }
    std::vector<RS_Entity*> result;
    for (auto* side : {&left, &right}) {
        for (std::unique_ptr<RS_Entity>& entity : side->entities) {
            result.push_back(entity.release());
        }
    }
    return result;
}
