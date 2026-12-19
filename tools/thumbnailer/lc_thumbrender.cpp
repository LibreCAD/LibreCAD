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

#include "lc_thumbrender.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace lc_thumb {

GdiplusSession::GdiplusSession() {
    Gdiplus::GdiplusStartupInput input;
    m_ok = Gdiplus::GdiplusStartup(&m_token, &input, nullptr) == Gdiplus::Ok;
}

GdiplusSession::~GdiplusSession() {
    if (m_ok) {
        Gdiplus::GdiplusShutdown(m_token);
    }
}

namespace {

constexpr double kPi = 3.14159265358979323846;
/** Cap height of a typical sans-serif face, as a fraction of its em. */
constexpr double kCapToEm = 0.716;
/** GDI+ misbehaves with huge coordinates; nothing visible lies this far out. */
constexpr float kCoordLimit = 1.0e6f;

std::wstring widen(const std::string& utf8) {
    if (utf8.empty()) {
        return {};
    }
    const int n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()),
                                      nullptr, 0);
    std::wstring out(static_cast<std::size_t>(std::max(n, 0)), L'\0');
    if (n > 0) {
        MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), n);
    }
    return out;
}

struct View {
    double scale = 1.0;
    double ox = 0.0;   // pixel x of world minX
    double oy = 0.0;   // pixel y of world minY (y grows downwards)
    double minX = 0.0, minY = 0.0;

    Gdiplus::PointF map(const Point& p) const {
        const double x = ox + (p.x - minX) * scale;
        const double y = oy - (p.y - minY) * scale;
        return {std::clamp(static_cast<float>(x), -kCoordLimit, kCoordLimit),
                std::clamp(static_cast<float>(y), -kCoordLimit, kCoordLimit)};
    }
};

Gdiplus::Color toColor(const Rgb& c, std::uint8_t alpha = 255) {
    return Gdiplus::Color(alpha, c.r, c.g, c.b);
}

/** Like LibreCAD's view: a colour too close to the background is inverted. */
Rgb visibleOn(const Rgb& c, const Rgb& background) {
    const int d = std::abs(c.r - background.r) + std::abs(c.g - background.g)
                  + std::abs(c.b - background.b);
    if (d >= 48) {
        return c;
    }
    return {static_cast<std::uint8_t>(255 - background.r),
            static_cast<std::uint8_t>(255 - background.g),
            static_cast<std::uint8_t>(255 - background.b)};
}

/** Font metrics as fractions of the em, shared by measuring and drawing. */
struct FontMetrics {
    double ascent = 0.9;
    double descent = 0.2;
};

FontMetrics metricsOf(const Gdiplus::FontFamily& family) {
    FontMetrics m;
    const UINT16 em = family.GetEmHeight(Gdiplus::FontStyleRegular);
    if (em != 0) {
        m.ascent = static_cast<double>(family.GetCellAscent(Gdiplus::FontStyleRegular)) / em;
        m.descent = static_cast<double>(family.GetCellDescent(Gdiplus::FontStyleRegular)) / em;
    }
    return m;
}

/** Height of the text's baseline above its anchor, in units of cap height and em. */
double baselineOffset(const FlatText& t, double cap, const FontMetrics& m, double em) {
    switch (t.vAlign) {
    case 1:
        return m.descent * em;   // bottom of the descenders on the anchor
    case 2:
        return -cap / 2.0;       // middle of the capitals on the anchor
    case 3:
        return -cap;             // top of the capitals on the anchor
    default:
        return 0.0;              // baseline on the anchor
    }
}

double alignOffset(const FlatText& t, double width) {
    if (t.hAlign == 1) {
        return -width / 2.0;
    }
    if (t.hAlign == 2) {
        return -width;
    }
    return 0.0;
}

/** Adds the corners of a text's box, in world units, to the bounds. */
void addTextBox(Bounds& bounds, const FlatText& t, double widthEm, const FontMetrics& m) {
    const double em = t.height / kCapToEm;
    const double width = widthEm * em * t.widthFactor;
    const double x0 = alignOffset(t, width);
    const double base = baselineOffset(t, t.height, m, em);
    const double y0 = base - m.descent * em;
    const double y1 = base + t.height;
    const double c = std::cos(t.angle);
    const double s = std::sin(t.angle);
    for (const double lx : {x0, x0 + width}) {
        for (const double ly : {y0, y1}) {
            const double x = t.mirrorX ? -lx : lx;
            bounds.add({t.at.x + x * c - ly * s, t.at.y + x * s + ly * c});
        }
    }
}

void drawText(Gdiplus::Graphics& g, const FlatText& t, const std::wstring& text, double widthEm,
              const View& view, const Gdiplus::FontFamily& family, const FontMetrics& m,
              const Rgb& background) {
    const double capPx = t.height * view.scale;
    if (capPx < 2.0 || capPx > 4000.0 || text.empty()) {
        return;   // illegible or absurd: leave it out
    }
    const double emPx = capPx / kCapToEm;
    Gdiplus::Font font(&family, static_cast<float>(emPx), Gdiplus::FontStyleRegular,
                       Gdiplus::UnitPixel);
    if (font.GetLastStatus() != Gdiplus::Ok) {
        return;
    }
    // Device space grows downwards, so the baseline offset changes sign.
    const float x = static_cast<float>(alignOffset(t, widthEm * emPx));
    const float y = static_cast<float>(-baselineOffset(t, capPx, m, emPx) - m.ascent * emPx);

    const Gdiplus::PointF at = view.map(t.at);
    const Gdiplus::GraphicsState state = g.Save();
    g.TranslateTransform(at.X, at.Y);
    g.RotateTransform(static_cast<float>(-t.angle * 180.0 / kPi));
    const float sx = static_cast<float>(t.widthFactor > 0.0 ? t.widthFactor : 1.0);
    g.ScaleTransform(t.mirrorX ? -sx : sx, 1.0f);
    Gdiplus::SolidBrush brush(toColor(visibleOn(t.color, background)));
    g.DrawString(text.c_str(), static_cast<INT>(text.size()), &font, Gdiplus::PointF(x, y),
                 Gdiplus::StringFormat::GenericTypographic(), &brush);
    g.Restore(state);
}

} // namespace

std::unique_ptr<Gdiplus::Bitmap> render(const Scene& scene, unsigned maxSize,
                                        const RenderOptions& options) {
    if (scene.empty() || !scene.bounds.valid || maxSize == 0) {
        return nullptr;
    }
    maxSize = std::min(maxSize, 4096u);

    Gdiplus::FontFamily arial(L"Arial");
    const Gdiplus::FontFamily* family = &arial;
    if (arial.GetLastStatus() != Gdiplus::Ok) {
        family = Gdiplus::FontFamily::GenericSansSerif();
    }
    const FontMetrics metrics = metricsOf(*family);

    // The scene's own bounds only guess at text widths; measure them.
    Bounds bounds;
    for (const FlatPath& path : scene.paths) {
        for (const auto& ring : path.rings) {
            for (const Point& p : ring) {
                bounds.add(p);
            }
        }
    }
    std::vector<std::wstring> texts(scene.texts.size());
    std::vector<double> widthsEm(scene.texts.size(), 0.0);
    if (!scene.texts.empty()) {
        constexpr float kProbeEm = 100.0f;
        Gdiplus::Bitmap probe(1, 1, PixelFormat32bppARGB);
        Gdiplus::Graphics pg(&probe);
        Gdiplus::Font font(family, kProbeEm, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        for (std::size_t i = 0; i < scene.texts.size(); ++i) {
            texts[i] = widen(scene.texts[i].utf8);
            Gdiplus::RectF box;
            if (!texts[i].empty()
                && pg.MeasureString(texts[i].c_str(), static_cast<INT>(texts[i].size()), &font,
                                    Gdiplus::PointF(0, 0),
                                    Gdiplus::StringFormat::GenericTypographic(), &box)
                       == Gdiplus::Ok) {
                widthsEm[i] = box.Width / kProbeEm;
            }
            addTextBox(bounds, scene.texts[i], widthsEm[i], metrics);
        }
    }
    if (!bounds.valid) {
        return nullptr;
    }
    const double bw = bounds.maxX - bounds.minX;
    const double bh = bounds.maxY - bounds.minY;

    // Keep the drawing's shape, but never thinner than a quarter of the box.
    unsigned w = maxSize;
    unsigned h = maxSize;
    if (bw > 0.0 && bh > 0.0) {
        if (bw >= bh) {
            h = std::max(maxSize / 4, static_cast<unsigned>(std::lround(maxSize * bh / bw)));
        } else {
            w = std::max(maxSize / 4, static_cast<unsigned>(std::lround(maxSize * bw / bh)));
        }
    }
    w = std::max(w, 1u);
    h = std::max(h, 1u);

    auto bitmap = std::make_unique<Gdiplus::Bitmap>(static_cast<INT>(w), static_cast<INT>(h),
                                                    PixelFormat32bppARGB);
    if (bitmap->GetLastStatus() != Gdiplus::Ok) {
        return nullptr;
    }
    Gdiplus::Graphics g(bitmap.get());
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAlias);
    g.Clear(toColor(options.background));

    const double margin = std::max(1.0, options.margin * std::min(w, h));
    const double availW = std::max(1.0, w - 2.0 * margin);
    const double availH = std::max(1.0, h - 2.0 * margin);
    View view;
    view.minX = bounds.minX;
    view.minY = bounds.minY;
    if (bw > 0.0 && bh > 0.0) {
        view.scale = std::min(availW / bw, availH / bh);
    } else if (bw > 0.0) {
        view.scale = availW / bw;
    } else if (bh > 0.0) {
        view.scale = availH / bh;
    }
    // Centre the drawing in the bitmap.
    view.ox = (w - bw * view.scale) / 2.0;
    view.oy = h - (h - bh * view.scale) / 2.0;

    const float penWidth = std::max(1.0f, static_cast<float>(std::min(w, h)) / 320.0f);
    std::vector<Gdiplus::PointF> pts;

    // Fills first, so outlines stay visible on top of them.
    for (int pass = 0; pass < 2; ++pass) {
        for (const FlatPath& path : scene.paths) {
            if (path.fill != (pass == 0)) {
                continue;
            }
            const Rgb color = visibleOn(path.color, options.background);
            if (path.fill) {
                Gdiplus::GraphicsPath gp(Gdiplus::FillModeAlternate);
                for (const auto& ring : path.rings) {
                    if (ring.size() < 3) {
                        continue;
                    }
                    pts.clear();
                    for (const Point& p : ring) {
                        pts.push_back(view.map(p));
                    }
                    gp.AddPolygon(pts.data(), static_cast<INT>(pts.size()));
                }
                Gdiplus::SolidBrush brush(toColor(color, path.alpha));
                g.FillPath(&brush, &gp);
                continue;
            }
            Gdiplus::Pen pen(toColor(color), penWidth);
            pen.SetLineJoin(Gdiplus::LineJoinRound);
            for (const auto& ring : path.rings) {
                pts.clear();
                for (const Point& p : ring) {
                    const Gdiplus::PointF q = view.map(p);
                    // Drop points that land on the previous pixel.
                    if (!pts.empty() && std::fabs(pts.back().X - q.X) < 0.25f
                        && std::fabs(pts.back().Y - q.Y) < 0.25f) {
                        continue;
                    }
                    pts.push_back(q);
                }
                if (pts.size() == 1) {
                    Gdiplus::SolidBrush dot(toColor(color));
                    g.FillRectangle(&dot, pts[0].X - penWidth / 2.0f, pts[0].Y - penWidth / 2.0f,
                                    penWidth, penWidth);
                } else if (pts.size() > 1) {
                    g.DrawLines(&pen, pts.data(), static_cast<INT>(pts.size()));
                }
            }
        }
    }

    for (std::size_t i = 0; i < scene.texts.size(); ++i) {
        drawText(g, scene.texts[i], texts[i], widthsEm[i], view, *family, metrics,
                 options.background);
    }
    return bitmap;
}

} // namespace lc_thumb
