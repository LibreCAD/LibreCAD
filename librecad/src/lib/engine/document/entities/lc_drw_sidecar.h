/****************************************************************************
** This file is part of LibreCAD, a 2D CAD program.
** SPDX-License-Identifier: GPL-2.0-or-later
****************************************************************************/
#ifndef LC_DRW_SIDECAR_H
#define LC_DRW_SIDECAR_H

#include <cstring>

class RS_Entity;

namespace lc::drwsidecar {
constexpr const char* point = "LibreCAD_POINT_EXTRUSION";
constexpr const char* line = "LibreCAD_LINE_EXTRUSION";
constexpr const char* circle = "LibreCAD_CIRCLE_OCS";
constexpr const char* arc = "LibreCAD_ARC_OCS";
constexpr const char* line3d = "LibreCAD_3DLINE";
constexpr const char* ray = "LibreCAD_RAY";
constexpr const char* xline = "LibreCAD_XLINE";
constexpr const char* trace = "LibreCAD_TRACE";
constexpr const char* solid = "LibreCAD_SOLID";
constexpr const char* face3d = "LibreCAD_3DFACE";
constexpr const char* underlay = "LibreCAD_UNDERLAY";
constexpr const char* textOcs = "LibreCAD_TEXT_OCS";
constexpr const char* mtextOcs = "LibreCAD_MTEXT_OCS";
constexpr const char* attrib = "LibreCAD_INSERT_ATTRIB";
constexpr const char* attribMtext = "LibreCAD_INSERT_ATTRIB_MTEXT";
constexpr const char* attribMtextCommon = "LibreCAD_INSERT_ATTRIB_MTEXT_COMMON";
constexpr const char* attribMtextXdata = "LibreCAD_INSERT_ATTRIB_MTEXT_XDATA";

// Internal access to entity-owned format state. It is separate from the
// public, application-defined XDATA stream and is copied by entity cloning.
enum class EllipsePlane { Absent, Safe, Unsafe };
class Access {
public:
    static void retainEllipsePlane(RS_Entity& entity, double z, bool supported);
    static EllipsePlane ellipsePlane(const RS_Entity& entity, double& z);
};

enum class Roles { XData, Plane, Corners, Snapshot, Unqualified };

// These marker groups encode typed source fields, not application XDATA.
// Plane groups are rebuilt from the edited 2D geometry plus stored plane data;
// all four coordinate fields of a corner group are world positions.
inline Roles roles(const char* marker) {
    if (!marker) return Roles::XData;
    if (!std::strcmp(marker, point) || !std::strcmp(marker, line) ||
        !std::strcmp(marker, circle) || !std::strcmp(marker, arc) ||
        !std::strcmp(marker, line3d) || !std::strcmp(marker, textOcs) ||
        !std::strcmp(marker, mtextOcs)) return Roles::Plane;
    if (!std::strcmp(marker, trace) || !std::strcmp(marker, solid) ||
        !std::strcmp(marker, face3d)) return Roles::Corners;
    if (!std::strcmp(marker, attrib) || !std::strcmp(marker, attribMtext) ||
        !std::strcmp(marker, attribMtextCommon) || !std::strcmp(marker, attribMtextXdata))
        return Roles::Snapshot;
    if (!std::strcmp(marker, ray) || !std::strcmp(marker, xline) ||
        !std::strcmp(marker, underlay)) return Roles::Unqualified;
    return Roles::XData;
}
} // namespace lc::drwsidecar
#endif
