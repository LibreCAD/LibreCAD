/****************************************************************************
**
** This file is part of the LibreCAD project, a 2D CAD program
**
** Copyright (C) 2026 LibreCAD (librecad.org)
**
** This file may be distributed and/or modified under the terms of the
** GNU General Public License as published by the Free Software
** Foundation either version 2 of the License, or (at your option)
**  any later version.
**
** This program is distributed in the hope that it will be useful,
** but WITHOUT ANY WARRANTY; without even the implied warranty of
** MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
** GNU General Public License for more details.
**
** You should have received a copy of the GNU General Public License
** along with this program; if not, write to the Free Software
** Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301
* USA
**
**********************************************************************/

// Thumbnail scene: reads a DXF or DWG with libdxfrw and flattens its model
// space into plain coloured polylines, fills and text runs in world
// coordinates. It has no Qt and no platform dependency, so a thumbnailer for
// any desktop can draw the result with whatever 2D API it has.

#ifndef LC_THUMBSCENE_H
#define LC_THUMBSCENE_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace lc_thumb {

struct Point {
    double x = 0.0;
    double y = 0.0;
};

struct Rgb {
    std::uint8_t r = 255;
    std::uint8_t g = 255;
    std::uint8_t b = 255;
};

/** A polyline to stroke, or a set of rings to fill (even-odd). */
struct FlatPath {
    std::vector<std::vector<Point>> rings;
    Rgb color;
    bool fill = false;
    /** Fill opacity 0..255; pattern hatches are drawn as a light wash. */
    std::uint8_t alpha = 255;
    bool closed = false;
};

/** One line of text, already placed in world coordinates. */
struct FlatText {
    std::string utf8;
    Point at;              ///< alignment point
    double height = 0.0;   ///< cap height in world units
    double angle = 0.0;    ///< radians, counter-clockwise
    double widthFactor = 1.0;
    int hAlign = 0;        ///< 0 left, 1 centre, 2 right
    int vAlign = 0;        ///< 0 baseline, 1 bottom, 2 middle, 3 top
    bool mirrorX = false;
    Rgb color;
};

struct Bounds {
    double minX = 0.0, minY = 0.0, maxX = 0.0, maxY = 0.0;
    bool valid = false;
    void add(const Point& p);
};

struct Scene {
    std::vector<FlatPath> paths;
    std::vector<FlatText> texts;
    Bounds bounds;
    /** True when a budget stopped the flattening early. */
    bool truncated = false;

    bool empty() const { return paths.empty() && texts.empty(); }
};

struct LoadOptions {
    /** Stop after this many points have been produced. */
    std::size_t maxPoints = 2'000'000;
    /** Nested block references deeper than this are skipped. */
    int maxInsertDepth = 16;
    /** Draw TEXT, MTEXT and attribute values. */
    bool includeText = true;
};

/**
 * Parse a drawing held in memory and flatten its model space.
 * DWG is recognised by its "AC10" signature, binary DXF by its sentinel;
 * anything else is read as ASCII DXF.
 * @param tempDir directory for a scratch copy, needed only for binary DXF,
 *        which libdxfrw reads from a file. Empty skips binary DXF.
 * @return false if the data could not be parsed at all.
 */
bool loadScene(const std::uint8_t* data, std::size_t size, Scene& out,
               const LoadOptions& options = {},
               const std::string& tempDir = {});

/** Convenience: read a file from disk and call loadScene(). */
bool loadSceneFromFile(const std::string& path, Scene& out,
                       const LoadOptions& options = {});

} // namespace lc_thumb

#endif // LC_THUMBSCENE_H
