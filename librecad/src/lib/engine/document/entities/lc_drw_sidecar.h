/****************************************************************************
** This file is part of LibreCAD, a 2D CAD program.
** SPDX-License-Identifier: GPL-2.0-or-later
****************************************************************************/
#ifndef LC_DRW_SIDECAR_H
#define LC_DRW_SIDECAR_H

#include <cstring>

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

enum class Roles { XData, Plane, Corners, Unqualified };

// These marker groups encode typed source fields, not application XDATA.
// Plane groups are rebuilt from the edited 2D geometry plus stored plane data;
// all four coordinate fields of a corner group are world positions.
inline Roles roles(const char* marker) {
    if (!marker) return Roles::XData;
    if (!std::strcmp(marker, point) || !std::strcmp(marker, line) ||
        !std::strcmp(marker, circle) || !std::strcmp(marker, arc) ||
        !std::strcmp(marker, line3d)) return Roles::Plane;
    if (!std::strcmp(marker, trace) || !std::strcmp(marker, solid) ||
        !std::strcmp(marker, face3d)) return Roles::Corners;
    if (!std::strcmp(marker, ray) || !std::strcmp(marker, xline)) return Roles::Unqualified;
    return Roles::XData;
}
} // namespace lc::drwsidecar
#endif
