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

// lcthumb: renders a DXF or DWG to a PNG with the same code the Explorer
// thumbnail handler uses. For testing and for looking at a preview without
// registering anything.
//
//   lcthumb <drawing.dxf|.dwg> <out.png> [size]

#include <cstdio>
#include <cwchar>
#include <string>
#include <vector>

#include "lc_thumbrender.h"
#include "lc_thumbscene.h"

namespace {

std::string toUtf8(const wchar_t* s) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, s, -1, nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<std::size_t>(n > 0 ? n - 1 : 0), '\0');
    if (n > 1) {
        WideCharToMultiByte(CP_UTF8, 0, s, -1, out.data(), n, nullptr, nullptr);
    }
    return out;
}

bool pngEncoder(CLSID& clsid) {
    UINT count = 0;
    UINT bytes = 0;
    if (Gdiplus::GetImageEncodersSize(&count, &bytes) != Gdiplus::Ok || bytes == 0) {
        return false;
    }
    std::vector<std::uint8_t> buffer(bytes);
    auto* codecs = reinterpret_cast<Gdiplus::ImageCodecInfo*>(buffer.data());
    if (Gdiplus::GetImageEncoders(count, bytes, codecs) != Gdiplus::Ok) {
        return false;
    }
    for (UINT i = 0; i < count; ++i) {
        if (std::wcscmp(codecs[i].MimeType, L"image/png") == 0) {
            clsid = codecs[i].Clsid;
            return true;
        }
    }
    return false;
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) {
        std::fwprintf(stderr, L"usage: %ls <drawing.dxf|.dwg> <out.png> [size]\n", argv[0]);
        return 2;
    }
    unsigned size = 256;
    if (argc > 3) {
        size = static_cast<unsigned>(std::wcstoul(argv[3], nullptr, 10));
        if (size == 0) {
            size = 256;
        }
    }

    lc_thumb::Scene scene;
    if (!lc_thumb::loadSceneFromFile(toUtf8(argv[1]), scene)) {
        std::fwprintf(stderr, L"lcthumb: cannot read %ls\n", argv[1]);
        return 1;
    }
    std::size_t points = 0;
    for (const auto& p : scene.paths) {
        for (const auto& r : p.rings) {
            points += r.size();
        }
    }
    std::wprintf(L"paths %zu, points %zu, texts %zu%ls\n", scene.paths.size(), points,
                 scene.texts.size(), scene.truncated ? L" (truncated)" : L"");
    if (_wgetenv(L"LCTHUMB_DUMP") != nullptr) {
        std::wprintf(L"bounds %g %g .. %g %g\n", scene.bounds.minX, scene.bounds.minY,
                     scene.bounds.maxX, scene.bounds.maxY);
        for (const auto& p : scene.paths) {
            std::wprintf(L"path rgb %d,%d,%d fill %d rings %zu first %g,%g\n", p.color.r,
                         p.color.g, p.color.b, p.fill ? 1 : 0, p.rings.size(),
                         p.rings[0][0].x, p.rings[0][0].y);
        }
        for (const auto& t : scene.texts) {
            std::wprintf(L"text h %g at %g,%g rgb %d,%d,%d\n", t.height, t.at.x, t.at.y,
                         t.color.r, t.color.g, t.color.b);
        }
    }
    if (scene.empty()) {
        std::fwprintf(stderr, L"lcthumb: nothing to draw in %ls\n", argv[1]);
        return 1;
    }

    lc_thumb::GdiplusSession gdiplus;
    if (!gdiplus.ok()) {
        std::fwprintf(stderr, L"lcthumb: GDI+ failed to start\n");
        return 1;
    }
    auto bitmap = lc_thumb::render(scene, size);
    CLSID png;
    if (!bitmap || !pngEncoder(png) || bitmap->Save(argv[2], &png, nullptr) != Gdiplus::Ok) {
        std::fwprintf(stderr, L"lcthumb: cannot write %ls\n", argv[2]);
        return 1;
    }
    std::wprintf(L"wrote %ls (%ux%u)\n", argv[2], bitmap->GetWidth(), bitmap->GetHeight());
    return 0;
}
