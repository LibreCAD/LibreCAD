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

// Draws a thumbnail scene with GDI+ (Windows only).

#ifndef LC_THUMBRENDER_H
#define LC_THUMBRENDER_H

#include <algorithm>
#include <memory>

#include <windows.h>
// GDI+ headers expect min and max, which NOMINMAX hides.
namespace Gdiplus {
using std::max;
using std::min;
}
#include <gdiplus.h>

#include "lc_thumbscene.h"

namespace lc_thumb {

struct RenderOptions {
    /** LibreCAD's default drawing background. */
    Rgb background{0, 0, 0};
    /** Blank border around the drawing, as a fraction of the size. */
    double margin = 0.04;
};

/** Starts GDI+ for the lifetime of the object. */
class GdiplusSession {
public:
    GdiplusSession();
    ~GdiplusSession();
    GdiplusSession(const GdiplusSession&) = delete;
    GdiplusSession& operator=(const GdiplusSession&) = delete;
    bool ok() const { return m_ok; }

private:
    ULONG_PTR m_token = 0;
    bool m_ok = false;
};

/**
 * Renders the scene fitted into a box of at most maxSize x maxSize pixels,
 * keeping the drawing's aspect ratio. Needs a live GdiplusSession.
 * @return nullptr if the scene is empty or GDI+ fails.
 */
std::unique_ptr<Gdiplus::Bitmap> render(const Scene& scene, unsigned maxSize,
                                        const RenderOptions& options = {});

} // namespace lc_thumb

#endif // LC_THUMBRENDER_H
