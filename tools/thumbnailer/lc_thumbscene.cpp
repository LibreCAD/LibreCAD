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

#include "lc_thumbscene.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <random>
#include <unordered_map>
#include <utility>

#include "drw_interface.h"
#include "libdwgr.h"
#include "libdxfrw.h"

namespace lc_thumb {

void Bounds::add(const Point& p) {
    if (!std::isfinite(p.x) || !std::isfinite(p.y)) {
        return;
    }
    if (!valid) {
        minX = maxX = p.x;
        minY = maxY = p.y;
        valid = true;
        return;
    }
    minX = std::min(minX, p.x);
    maxX = std::max(maxX, p.x);
    minY = std::min(minY, p.y);
    maxY = std::max(maxY, p.y);
}

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kTwoPi = 2.0 * kPi;
/** Segments used for a full circle; arcs get a proportional share. */
constexpr int kCircleSegments = 96;

using Ring = std::vector<Point>;

/** 2D affine map: x' = a x + c y + e, y' = b x + d y + f. */
struct Affine {
    double a = 1.0, b = 0.0, c = 0.0, d = 1.0, e = 0.0, f = 0.0;

    Point map(const Point& p) const {
        return {a * p.x + c * p.y + e, b * p.x + d * p.y + f};
    }
    Point mapVector(const Point& v) const {
        return {a * v.x + c * v.y, b * v.x + d * v.y};
    }
    bool mirrored() const { return a * d - b * c < 0.0; }

    /** this ∘ inner: apply inner first, then this. */
    Affine operator*(const Affine& inner) const {
        Affine r;
        r.a = a * inner.a + c * inner.b;
        r.b = b * inner.a + d * inner.b;
        r.c = a * inner.c + c * inner.d;
        r.d = b * inner.c + d * inner.d;
        r.e = a * inner.e + c * inner.f + e;
        r.f = b * inner.e + d * inner.f + f;
        return r;
    }

    static Affine translate(double x, double y) {
        Affine t;
        t.e = x;
        t.f = y;
        return t;
    }
    static Affine rotate(double angle) {
        Affine r;
        r.a = std::cos(angle);
        r.b = std::sin(angle);
        r.c = -r.b;
        r.d = r.a;
        return r;
    }
    static Affine scale(double sx, double sy) {
        Affine s;
        s.a = sx;
        s.d = sy;
        return s;
    }
};

double length(const Point& v) { return std::hypot(v.x, v.y); }

/** Upper-cased key: DXF table and block names are case-insensitive. */
std::string key(const std::string& name) {
    std::string k = name;
    std::transform(k.begin(), k.end(), k.begin(), [](unsigned char ch) {
        return static_cast<char>(std::toupper(ch));
    });
    return k;
}

/** True for an OCS whose normal is the negative Z axis (a mirrored 2D entity). */
bool flippedNormal(const DRW_Coord& n) {
    return std::fabs(n.x) < 1.0 / 64.0 && std::fabs(n.y) < 1.0 / 64.0 && n.z < 0.0;
}

// ---------------------------------------------------------------------------
// Tessellation

int segmentsFor(double sweep) {
    const int n = static_cast<int>(std::ceil(std::fabs(sweep) / kTwoPi * kCircleSegments));
    return std::clamp(n, 2, kCircleSegments);
}

/** Points along a circular arc from angle a0, turning by sweep (signed, radians). */
void appendArc(Ring& out, const Point& c, double r, double a0, double sweep,
               bool skipFirst = false) {
    const int n = segmentsFor(sweep);
    for (int i = skipFirst ? 1 : 0; i <= n; ++i) {
        const double t = a0 + sweep * i / n;
        out.push_back({c.x + r * std::cos(t), c.y + r * std::sin(t)});
    }
}

/** Counter-clockwise sweep from a0 to a1, a full turn when they coincide. */
double ccwSweep(double a0, double a1) {
    double s = std::fmod(a1 - a0, kTwoPi);
    if (s <= 1.0e-10) {
        s += kTwoPi;
    }
    return s;
}

/** Points along an ellipse; major is the major-axis vector from the centre. */
void appendEllipse(Ring& out, const Point& c, const Point& major, double ratio,
                   double t0, double sweep, bool skipFirst = false) {
    const Point minor{-major.y * ratio, major.x * ratio};
    const int n = segmentsFor(sweep);
    for (int i = skipFirst ? 1 : 0; i <= n; ++i) {
        const double t = t0 + sweep * i / n;
        const double ct = std::cos(t);
        const double st = std::sin(t);
        out.push_back({c.x + major.x * ct + minor.x * st,
                       c.y + major.y * ct + minor.y * st});
    }
}

/** Polyline segment p1→p2 with a DXF bulge; p1 is assumed already in out. */
void appendBulge(Ring& out, const Point& p1, const Point& p2, double bulge) {
    if (std::fabs(bulge) < 1.0e-9 || !std::isfinite(bulge)) {
        out.push_back(p2);
        return;
    }
    const double dx = p2.x - p1.x;
    const double dy = p2.y - p1.y;
    const double chord = std::hypot(dx, dy);
    if (chord < 1.0e-12) {
        out.push_back(p2);
        return;
    }
    // Distance from the chord midpoint to the centre, along the left normal.
    const double h = chord * (1.0 - bulge * bulge) / (4.0 * bulge);
    const Point mid{(p1.x + p2.x) / 2.0, (p1.y + p2.y) / 2.0};
    const Point centre{mid.x - dy / chord * h, mid.y + dx / chord * h};
    const double r = std::hypot(p1.x - centre.x, p1.y - centre.y);
    const double a0 = std::atan2(p1.y - centre.y, p1.x - centre.x);
    appendArc(out, centre, r, a0, 4.0 * std::atan(bulge), true);
}

/** Evaluate a (possibly rational) B-spline with de Boor's algorithm. */
Ring tessellateSpline(const DRW_Spline& s) {
    Ring out;
    std::vector<Point> ctrl;
    ctrl.reserve(s.controllist.size());
    for (const auto& p : s.controllist) {
        if (p) {
            ctrl.push_back({p->x, p->y});
        }
    }
    const int p = s.degree;
    const int n = static_cast<int>(ctrl.size());

    if (n < 2 || p < 1 || n <= p) {
        // No usable control net: fall back to the fit points.
        for (const auto& fp : s.fitlist) {
            if (fp) {
                out.push_back({fp->x, fp->y});
            }
        }
        if (out.empty()) {
            out = ctrl;
        }
        return out;
    }

    std::vector<double> knots = s.knotslist;
    if (static_cast<int>(knots.size()) != n + p + 1) {
        // Missing or inconsistent knots: use a clamped uniform vector.
        knots.clear();
        for (int i = 0; i < n + p + 1; ++i) {
            if (i <= p) {
                knots.push_back(0.0);
            } else if (i >= n) {
                knots.push_back(1.0);
            } else {
                knots.push_back(static_cast<double>(i - p) / (n - p));
            }
        }
    }
    std::vector<double> w(n, 1.0);
    if (static_cast<int>(s.weightlist.size()) == n) {
        for (int i = 0; i < n; ++i) {
            w[i] = s.weightlist[i] > 0.0 ? s.weightlist[i] : 1.0;
        }
    }

    const double u0 = knots[p];
    const double u1 = knots[n];
    if (!(u1 > u0)) {
        return ctrl;
    }
    const int samples = std::clamp(n * 12, 32, 4000);
    std::vector<double> hx(p + 1), hy(p + 1), hw(p + 1);
    for (int i = 0; i <= samples; ++i) {
        const double u = (i == samples) ? u1 : u0 + (u1 - u0) * i / samples;
        int k = p;
        while (k < n - 1 && u >= knots[k + 1]) {
            ++k;
        }
        for (int j = 0; j <= p; ++j) {
            const int idx = k - p + j;
            hw[j] = w[idx];
            hx[j] = ctrl[idx].x * w[idx];
            hy[j] = ctrl[idx].y * w[idx];
        }
        for (int r = 1; r <= p; ++r) {
            for (int j = p; j >= r; --j) {
                const int idx = k - p + j;
                const double denom = knots[idx + p - r + 1] - knots[idx];
                const double alpha = denom > 0.0 ? (u - knots[idx]) / denom : 0.0;
                hx[j] = (1.0 - alpha) * hx[j - 1] + alpha * hx[j];
                hy[j] = (1.0 - alpha) * hy[j - 1] + alpha * hy[j];
                hw[j] = (1.0 - alpha) * hw[j - 1] + alpha * hw[j];
            }
        }
        if (hw[p] != 0.0) {
            out.push_back({hx[p] / hw[p], hy[p] / hw[p]});
        }
    }
    if ((s.flags & 1) != 0 && !out.empty()) {
        out.push_back(out.front());
    }
    return out;
}

// ---------------------------------------------------------------------------
// Text helpers

void appendUtf8(std::string& out, std::uint32_t cp) {
    if (cp < 0x80) {
        out += static_cast<char>(cp);
    } else if (cp < 0x800) {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

/** Decodes \U+XXXX escapes and the %%c, %%d, %%p specials. */
std::string decodeSpecials(const std::string& in) {
    std::string out;
    out.reserve(in.size());
    for (std::size_t i = 0; i < in.size(); ++i) {
        if (i + 7 <= in.size() && in.compare(i, 3, "\\U+") == 0) {
            const std::string hex = in.substr(i + 3, 4);
            if (std::all_of(hex.begin(), hex.end(),
                            [](unsigned char ch) { return std::isxdigit(ch) != 0; })) {
                appendUtf8(out, static_cast<std::uint32_t>(std::stoul(hex, nullptr, 16)));
                i += 6;
                continue;
            }
        }
        if (in[i] == '%' && i + 2 < in.size() && in[i + 1] == '%') {
            const char code = static_cast<char>(std::tolower(static_cast<unsigned char>(in[i + 2])));
            if (code == 'c') {
                appendUtf8(out, 0x00D8);
                i += 2;
                continue;
            }
            if (code == 'd') {
                appendUtf8(out, 0x00B0);
                i += 2;
                continue;
            }
            if (code == 'p') {
                appendUtf8(out, 0x00B1);
                i += 2;
                continue;
            }
            if (code == '%') {
                out += '%';
                i += 2;
                continue;
            }
            if (code == 'u' || code == 'o' || code == 'k') {
                i += 2;
                continue;
            }
        }
        out += in[i];
    }
    return out;
}

/** Strips MTEXT inline formatting and splits it into paragraphs. */
std::vector<std::string> mtextLines(const std::string& in) {
    std::vector<std::string> lines(1);
    for (std::size_t i = 0; i < in.size(); ++i) {
        const char ch = in[i];
        if (ch == '{' || ch == '}') {
            continue;
        }
        if (ch != '\\' || i + 1 >= in.size()) {
            lines.back() += ch;
            continue;
        }
        const char code = in[i + 1];
        switch (code) {
        case 'P':
            lines.emplace_back();
            ++i;
            break;
        case '~':
            lines.back() += ' ';
            ++i;
            break;
        case '\\':
        case '{':
        case '}':
            lines.back() += code;
            ++i;
            break;
        case 'L': case 'l': case 'O': case 'o': case 'K': case 'k': case 'N':
            ++i;
            break;
        case 'U':
            // \U+XXXX is decoded later.
            lines.back() += ch;
            break;
        case 'S': {
            // Stacked fraction "\Sa^b;" or "\Sa/b;" or "\Sa#b;": show as a/b.
            const std::size_t end = in.find(';', i + 2);
            std::string stack = in.substr(i + 2, end == std::string::npos ? std::string::npos
                                                                       : end - i - 2);
            std::replace(stack.begin(), stack.end(), '^', '/');
            std::replace(stack.begin(), stack.end(), '#', '/');
            lines.back() += stack;
            i = end == std::string::npos ? in.size() : end;
            break;
        }
        default: {
            // \f..; \H..; \C..; \A..; \W..; \T..; \Q..; and the like.
            const std::size_t end = in.find(';', i + 2);
            i = end == std::string::npos ? i + 1 : end;
            break;
        }
        }
    }
    for (auto& line : lines) {
        line = decodeSpecials(line);
    }
    return lines;
}

// ---------------------------------------------------------------------------
// Collected drawing

struct Style {
    std::string layer = "0";
    int aci = DRW::ColorByLayer;
    int rgb = -1;
};

struct Shape {
    Style style;
    std::vector<Ring> rings;
    bool fill = false;
    std::uint8_t alpha = 255;
    bool closed = false;
};

struct TextItem {
    Style style;
    FlatText text;   // colour is resolved when flattening
};

struct InsertItem {
    Style style;
    std::string block;   // key()'d
    Point at;
    double sx = 1.0, sy = 1.0, angle = 0.0;
    int cols = 1, rows = 1;
    double colSpace = 0.0, rowSpace = 0.0;
    bool mirrorX = false;
};

struct Container {
    Point base;
    std::vector<Shape> shapes;
    std::vector<TextItem> texts;
    std::vector<InsertItem> inserts;

    bool empty() const { return shapes.empty() && texts.empty() && inserts.empty(); }
};

struct LayerInfo {
    int aci = 7;
    int rgb = -1;
    bool visible = true;
};

Rgb aciToRgb(int aci) {
    if (aci < 1 || aci > 255 || aci == 7) {
        // ACI 7 is "black or white": the opposite of the background. The
        // scene is drawn on LibreCAD's black, and the renderer flips any
        // colour that would vanish into the background anyway.
        return {255, 255, 255};
    }
    return {DRW::dxfColors[aci][0], DRW::dxfColors[aci][1], DRW::dxfColors[aci][2]};
}

Rgb packedToRgb(int rgb) {
    return {static_cast<std::uint8_t>((rgb >> 16) & 0xFF),
            static_cast<std::uint8_t>((rgb >> 8) & 0xFF),
            static_cast<std::uint8_t>(rgb & 0xFF)};
}

/** Collects model space and block definitions from libdxfrw callbacks. */
class Collector : public DRW_Interface {
public:
    explicit Collector(const LoadOptions& options) : m_options(options) {}

    std::unordered_map<std::string, LayerInfo> layers;
    std::unordered_map<std::string, Container> blocks;
    Container model;
    Container paper;

    // --- tables ------------------------------------------------------------
    void addHeader(const DRW_Header*) override {}
    void addLType(const DRW_LType&) override {}
    void addLayer(const DRW_Layer& data) override {
        LayerInfo info;
        info.aci = data.color;
        info.rgb = data.color24;
        // A negative colour switches the layer off; flag 1 freezes it.
        info.visible = data.color >= 0 && (data.flags & 1) == 0;
        if (info.aci < 0) {
            info.aci = -info.aci;
        }
        layers[key(data.name)] = info;
    }
    void addDimStyle(const DRW_Dimstyle&) override {}
    void addVport(const DRW_Vport&) override {}
    void addTextStyle(const DRW_Textstyle&) override {}
    void addAppId(const DRW_AppId&) override {}

    // --- blocks ------------------------------------------------------------
    void addBlock(const DRW_Block& data) override {
        const std::string k = key(data.name);
        if (k.rfind("*MODEL_SPACE", 0) == 0 || k.rfind("*PAPER_SPACE", 0) == 0) {
            // Layout blocks: their entities arrive flagged with their space.
            m_current = nullptr;
            return;
        }
        Container& c = blocks[k];
        c.base = {data.basePoint.x, data.basePoint.y};
        m_current = &c;
    }
    void setBlock(int) override {}
    void endBlock() override { m_current = nullptr; }

    // --- entities ----------------------------------------------------------
    void addPoint(const DRW_Point& data) override {
        // A zero-length segment; the renderer draws it as a dot.
        Shape s = shapeFor(data);
        s.rings.push_back({{data.basePoint.x, data.basePoint.y},
                           {data.basePoint.x, data.basePoint.y}});
        push(data, std::move(s));
    }
    void addLine(const DRW_Line& data) override {
        Shape s = shapeFor(data);
        s.rings.push_back({{data.basePoint.x, data.basePoint.y},
                           {data.secPoint.x, data.secPoint.y}});
        push(data, std::move(s));
    }
    void addRay(const DRW_Ray&) override {}     // infinite: would wreck the extents
    void addXline(const DRW_Xline&) override {}
    void addCircle(const DRW_Circle& data) override {
        Shape s = shapeFor(data);
        Ring r;
        appendArc(r, {data.basePoint.x, data.basePoint.y}, data.radious, 0.0, kTwoPi);
        s.rings.push_back(std::move(r));
        s.closed = true;
        push(data, std::move(s));
    }
    void addArc(const DRW_Arc& data) override {
        Shape s = shapeFor(data);
        Ring r;
        appendArc(r, {data.basePoint.x, data.basePoint.y}, data.radious, data.staangle,
                  ccwSweep(data.staangle, data.endangle));
        s.rings.push_back(std::move(r));
        push(data, std::move(s));
    }
    void addEllipse(const DRW_Ellipse& data) override {
        Shape s = shapeFor(data);
        double t0 = data.staparam;
        double t1 = data.endparam;
        double sweep = (std::fabs(t1 - t0) < 1.0e-10) ? kTwoPi : ccwSweep(t0, t1);
        Ring r;
        appendEllipse(r, {data.basePoint.x, data.basePoint.y},
                      {data.secPoint.x, data.secPoint.y}, data.ratio, t0, sweep);
        s.closed = sweep >= kTwoPi - 1.0e-9;
        s.rings.push_back(std::move(r));
        push(data, std::move(s));
    }
    void addLWPolyline(const DRW_LWPolyline& data) override {
        // libdxfrw has already mirrored the vertices of a -Z polyline, so
        // only the arc direction is left to flip.
        const double bulgeSign = (data.haveExtrusion && flippedNormal(data.extPoint)) ? -1.0 : 1.0;
        std::vector<std::pair<Point, double>> v;
        for (const auto& vert : data.vertlist) {
            if (vert) {
                v.push_back({{vert->x, vert->y}, vert->bulge * bulgeSign});
            }
        }
        Shape s = shapeFor(data);
        s.closed = (data.flags & 1) != 0;
        s.rings.push_back(bulgeRing(v, s.closed));
        push(data, std::move(s));
    }
    void addPolyline(const DRW_Polyline& data) override {
        const bool mirror = flippedNormal(data.extPoint);
        auto pt = [mirror](const DRW_Coord& c) {
            return Point{mirror ? -c.x : c.x, c.y};
        };
        Shape s = shapeFor(data);
        if ((data.flags & 64) != 0) {
            // Polyface mesh: vertex records, then face records indexing them.
            std::vector<Point> verts;
            for (const auto& v : data.vertlist) {
                if (v && (v->flags & 64) != 0) {
                    verts.push_back(pt(v->basePoint));
                }
            }
            for (const auto& v : data.vertlist) {
                if (!v || (v->flags & 128) == 0 || (v->flags & 64) != 0) {
                    continue;
                }
                const int idx[4] = {v->vindex1, v->vindex2, v->vindex3, v->vindex4};
                int count = 0;
                while (count < 4 && idx[count] != 0) {
                    ++count;
                }
                for (int i = 0; i < count; ++i) {
                    const int a = idx[i];
                    const int b = std::abs(idx[(i + 1) % count]);
                    if (a <= 0) {
                        continue;   // negative index: invisible edge
                    }
                    if (a <= static_cast<int>(verts.size()) && b >= 1
                        && b <= static_cast<int>(verts.size())) {
                        s.rings.push_back({verts[a - 1], verts[b - 1]});
                    }
                }
            }
        } else if ((data.flags & 16) != 0) {
            // Polygon mesh: an M x N grid of vertices.
            const int m = data.vertexcount;
            const int n = data.facecount;
            std::vector<Point> verts;
            for (const auto& v : data.vertlist) {
                if (v) {
                    verts.push_back(pt(v->basePoint));
                }
            }
            if (m > 0 && n > 0 && static_cast<long long>(m) * n <= static_cast<long long>(verts.size())) {
                for (int i = 0; i < m; ++i) {
                    Ring r(verts.begin() + i * n, verts.begin() + (i + 1) * n);
                    if ((data.flags & 32) != 0) {
                        r.push_back(r.front());
                    }
                    s.rings.push_back(std::move(r));
                }
                for (int j = 0; j < n; ++j) {
                    Ring r;
                    for (int i = 0; i < m; ++i) {
                        r.push_back(verts[i * n + j]);
                    }
                    if ((data.flags & 1) != 0) {
                        r.push_back(r.front());
                    }
                    s.rings.push_back(std::move(r));
                }
            }
        } else {
            std::vector<std::pair<Point, double>> v;
            for (const auto& vert : data.vertlist) {
                // Flag 16 marks a spline frame control point, not on the curve.
                if (vert && (vert->flags & 16) == 0) {
                    v.push_back({pt(vert->basePoint), mirror ? -vert->bulge : vert->bulge});
                }
            }
            s.closed = (data.flags & 1) != 0;
            s.rings.push_back(bulgeRing(v, s.closed));
        }
        push(data, std::move(s));
    }
    void addSpline(const DRW_Spline* data) override {
        if (data == nullptr) {
            return;
        }
        Shape s = shapeFor(*data);
        s.rings.push_back(tessellateSpline(*data));
        push(*data, std::move(s));
    }
    void addKnot(const DRW_Entity&) override {}

    void addInsert(const DRW_Insert& data) override {
        InsertItem ins;
        ins.style = styleOf(data);
        ins.block = key(data.name);
        const bool mirror = flippedNormal(data.extPoint);
        ins.at = {mirror ? -data.basePoint.x : data.basePoint.x, data.basePoint.y};
        ins.mirrorX = mirror;
        ins.sx = data.xscale;
        ins.sy = data.yscale;
        ins.angle = data.angle;
        ins.cols = std::clamp(data.colcount, 1, 1000);
        ins.rows = std::clamp(data.rowcount, 1, 1000);
        ins.colSpace = data.colspace;
        ins.rowSpace = data.rowspace;
        if (Container* c = target(data)) {
            c->inserts.push_back(std::move(ins));
            // Attribute values are placed in the insert's own coordinates.
            if (m_options.includeText) {
                for (const auto& att : data.attlist) {
                    if (att && (att->attribFlags & 1) == 0 && att->visible) {
                        addTextTo(*c, *att);
                    }
                }
            }
        }
    }

    void addTrace(const DRW_Trace& data) override { addQuad(data, true); }
    void addSolid(const DRW_Solid& data) override { addQuad(data, true); }
    void add3dFace(const DRW_3Dface& data) override { addQuad(data, false); }

    void addText(const DRW_Text& data) override {
        if (!m_options.includeText) {
            return;
        }
        if (Container* c = target(data)) {
            addTextTo(*c, data);
        }
    }

    void addMText(const DRW_MText& data) override {
        if (!m_options.includeText || data.height <= 0.0) {
            return;
        }
        Container* c = target(data);
        if (c == nullptr) {
            return;
        }
        const std::vector<std::string> lines = mtextLines(data.text);
        const int attach = std::clamp(data.textgen, 1, 9);
        const int row = (attach - 1) / 3;   // 0 top, 1 middle, 2 bottom
        const int col = (attach - 1) % 3;   // 0 left, 1 centre, 2 right
        const double spacing = data.height * 5.0 / 3.0 * (data.interlin > 0.0 ? data.interlin : 1.0);
        const double total = data.height + spacing * (static_cast<double>(lines.size()) - 1.0);
        double top = 0.0;
        if (row == 1) {
            top = total / 2.0;
        } else if (row == 2) {
            top = total;
        }
        const double angle = data.angle * kPi / 180.0;
        const Affine place = Affine::translate(data.basePoint.x, data.basePoint.y) * Affine::rotate(angle);
        for (std::size_t i = 0; i < lines.size(); ++i) {
            if (lines[i].empty()) {
                continue;
            }
            TextItem t;
            t.style = styleOf(data);
            t.text.utf8 = lines[i];
            t.text.at = place.map({0.0, top - spacing * static_cast<double>(i)});
            t.text.height = data.height;
            t.text.angle = angle;
            t.text.hAlign = col;
            t.text.vAlign = 3;
            c->texts.push_back(std::move(t));
        }
    }

    void addDimAlign(const DRW_DimAligned* d) override { addDimension(d); }
    void addDimLinear(const DRW_DimLinear* d) override { addDimension(d); }
    void addDimRadial(const DRW_DimRadial* d) override { addDimension(d); }
    void addDimDiametric(const DRW_DimDiametric* d) override { addDimension(d); }
    void addDimAngular(const DRW_DimAngular* d) override { addDimension(d); }
    void addDimAngular3P(const DRW_DimAngular3p* d) override { addDimension(d); }
    void addDimOrdinate(const DRW_DimOrdinate* d) override { addDimension(d); }
    void addDimArc(const DRW_DimArc* d) override { addDimension(d); }

    void addLeader(const DRW_Leader* data) override {
        if (data == nullptr) {
            return;
        }
        Shape s = shapeFor(*data);
        Ring r;
        for (const auto& v : data->vertexlist) {
            if (v) {
                r.push_back({v->x, v->y});
            }
        }
        s.rings.push_back(std::move(r));
        push(*data, std::move(s));
    }

    void addHatch(const DRW_Hatch* data) override {
        if (data == nullptr) {
            return;
        }
        Shape s = shapeFor(*data);
        s.fill = true;
        s.closed = true;
        // Solid fills are opaque; patterns are drawn as a light wash.
        s.alpha = data->solid == 1 ? 255 : 64;
        for (const auto& loop : data->looplist) {
            if (!loop) {
                continue;
            }
            Ring ring = hatchLoop(*loop);
            if (ring.size() >= 3) {
                s.rings.push_back(std::move(ring));
            }
        }
        if (flippedNormal(data->extPoint)) {
            for (auto& ring : s.rings) {
                for (auto& p : ring) {
                    p.x = -p.x;
                }
            }
        }
        push(*data, std::move(s));
    }

    void addViewport(const DRW_Viewport&) override {}
    void addImage(const DRW_Image* data) override {
        if (data == nullptr) {
            return;
        }
        // Raster images are not loaded; show their frame.
        const Point o{data->basePoint.x, data->basePoint.y};
        const Point u{data->secPoint.x * data->sizeu, data->secPoint.y * data->sizeu};
        const Point v{data->vVector.x * data->sizev, data->vVector.y * data->sizev};
        Shape s = shapeFor(*data);
        s.closed = true;
        s.rings.push_back({o, {o.x + u.x, o.y + u.y}, {o.x + u.x + v.x, o.y + u.y + v.y},
                           {o.x + v.x, o.y + v.y}, o});
        push(*data, std::move(s));
    }
    void linkImage(const DRW_ImageDef*) override {}
    void addComment(const char*) override {}
    void addPlotSettings(const DRW_PlotSettings*) override {}

    // --- writing is never used ---------------------------------------------
    void writeHeader(DRW_Header&) override {}
    void writeBlocks() override {}
    void writeBlockRecords() override {}
    void writeEntities() override {}
    void writeLTypes() override {}
    void writeLayers() override {}
    void writeTextstyles() override {}
    void writeVports() override {}
    void writeDimstyles() override {}
    void writeObjects() override {}
    void writeAppId() override {}

private:
    const LoadOptions& m_options;
    Container* m_current = nullptr;

    static Style styleOf(const DRW_Entity& e) {
        Style s;
        s.layer = key(e.layer);
        s.aci = e.color;
        s.rgb = e.color24;
        return s;
    }

    static Shape shapeFor(const DRW_Entity& e) {
        Shape s;
        s.style = styleOf(e);
        return s;
    }

    /** Where an entity belongs: the open block, model space or paper space. */
    Container* target(const DRW_Entity& e) {
        if (!e.visible) {
            return nullptr;
        }
        if (m_current != nullptr) {
            return m_current;
        }
        return e.space == DRW::PaperSpace ? &paper : &model;
    }

    void push(const DRW_Entity& e, Shape&& s) {
        if (Container* c = target(e)) {
            s.rings.erase(std::remove_if(s.rings.begin(), s.rings.end(),
                                         [](const Ring& r) { return r.empty(); }),
                          s.rings.end());
            if (!s.rings.empty()) {
                c->shapes.push_back(std::move(s));
            }
        }
    }

    static Ring bulgeRing(const std::vector<std::pair<Point, double>>& v, bool closed) {
        Ring r;
        if (v.empty()) {
            return r;
        }
        r.push_back(v.front().first);
        for (std::size_t i = 0; i + 1 < v.size(); ++i) {
            appendBulge(r, v[i].first, v[i + 1].first, v[i].second);
        }
        if (closed && v.size() > 1) {
            appendBulge(r, v.back().first, v.front().first, v.back().second);
        }
        return r;
    }

    void addQuad(const DRW_Trace& data, bool filled) {
        // SOLID and TRACE store their corners in Z order: 1, 2, 4, 3.
        const Point p1{data.basePoint.x, data.basePoint.y};
        const Point p2{data.secPoint.x, data.secPoint.y};
        const Point p3{data.thirdPoint.x, data.thirdPoint.y};
        const Point p4{data.fourPoint.x, data.fourPoint.y};
        Shape s = shapeFor(data);
        s.closed = true;
        s.fill = filled;
        const bool triangle = std::fabs(p3.x - p4.x) < 1.0e-12 && std::fabs(p3.y - p4.y) < 1.0e-12;
        Ring r;
        if (filled) {
            r = triangle ? Ring{p1, p2, p3} : Ring{p1, p2, p4, p3};
        } else {
            r = triangle ? Ring{p1, p2, p3} : Ring{p1, p2, p3, p4};
        }
        r.push_back(p1);
        s.rings.push_back(std::move(r));
        push(data, std::move(s));
    }

    void addTextTo(Container& c, const DRW_Text& data) {
        if (data.height <= 0.0 || data.text.empty()) {
            return;
        }
        TextItem t;
        t.style = styleOf(data);
        t.text.utf8 = decodeSpecials(data.text);
        t.text.height = data.height;
        t.text.angle = data.angle * kPi / 180.0;
        t.text.widthFactor = data.widthscale > 0.0 ? data.widthscale : 1.0;
        t.text.mirrorX = (data.textgen & 2) != 0;

        Point base{data.basePoint.x, data.basePoint.y};
        Point align{data.secPoint.x, data.secPoint.y};
        const int h = data.alignH;
        const int v = data.alignV;
        if (h == DRW_Text::HAligned || h == DRW_Text::HFit) {
            // Spread between the two points: centre it on their midpoint.
            t.text.at = {(base.x + align.x) / 2.0, (base.y + align.y) / 2.0};
            t.text.angle = std::atan2(align.y - base.y, align.x - base.x);
            t.text.hAlign = 1;
            t.text.vAlign = 0;
        } else if (h == DRW_Text::HMiddle) {
            t.text.at = align;
            t.text.hAlign = 1;
            t.text.vAlign = 2;
        } else if (h == DRW_Text::HLeft && v == DRW_Text::VBaseLine) {
            t.text.at = base;
        } else {
            t.text.at = align;
            t.text.hAlign = std::clamp(h, 0, 2);
            t.text.vAlign = std::clamp(v, 0, 3);
        }
        if (flippedNormal(data.extPoint)) {
            t.text.at.x = -t.text.at.x;
            t.text.angle = kPi - t.text.angle;
            t.text.mirrorX = !t.text.mirrorX;
        }
        c.texts.push_back(std::move(t));
    }

    template <class Dim>
    void addDimension(const Dim* d) {
        if (d == nullptr) {
            return;
        }
        // The dimension's picture is the anonymous *D block it names.
        InsertItem ins;
        ins.style = styleOf(*d);
        ins.block = key(const_cast<Dim*>(d)->getName());
        if (ins.block.empty()) {
            return;
        }
        if (Container* c = target(*d)) {
            c->inserts.push_back(std::move(ins));
        }
    }

    static Ring hatchLoop(const DRW_HatchLoop& loop) {
        Ring r;
        for (const auto& obj : loop.objlist) {
            if (!obj) {
                continue;
            }
            const bool skipFirst = !r.empty();
            switch (obj->eType) {
            case DRW::LINE: {
                const auto* l = static_cast<const DRW_Line*>(obj.get());
                if (!skipFirst) {
                    r.push_back({l->basePoint.x, l->basePoint.y});
                }
                r.push_back({l->secPoint.x, l->secPoint.y});
                break;
            }
            case DRW::ARC: {
                const auto* a = static_cast<const DRW_Arc*>(obj.get());
                const Point c{a->basePoint.x, a->basePoint.y};
                if (a->isccw) {
                    appendArc(r, c, a->radious, a->staangle, ccwSweep(a->staangle, a->endangle),
                              skipFirst);
                } else {
                    // Clockwise edges store mirrored angles.
                    const double s0 = kTwoPi - a->staangle;
                    const double s1 = kTwoPi - a->endangle;
                    appendArc(r, c, a->radious, s0, -ccwSweep(s1, s0), skipFirst);
                }
                break;
            }
            case DRW::ELLIPSE: {
                const auto* e = static_cast<const DRW_Ellipse*>(obj.get());
                const Point c{e->basePoint.x, e->basePoint.y};
                const Point major{e->secPoint.x, e->secPoint.y};
                if (e->isccw) {
                    appendEllipse(r, c, major, e->ratio, e->staparam,
                                  ccwSweep(e->staparam, e->endparam), skipFirst);
                } else {
                    const double s0 = kTwoPi - e->staparam;
                    const double s1 = kTwoPi - e->endparam;
                    appendEllipse(r, c, major, e->ratio, s0, -ccwSweep(s1, s0), skipFirst);
                }
                break;
            }
            case DRW::SPLINE: {
                const Ring sp = tessellateSpline(*static_cast<const DRW_Spline*>(obj.get()));
                r.insert(r.end(), sp.begin() + (skipFirst && !sp.empty() ? 1 : 0), sp.end());
                break;
            }
            case DRW::LWPOLYLINE: {
                const auto* pl = static_cast<const DRW_LWPolyline*>(obj.get());
                std::vector<std::pair<Point, double>> v;
                for (const auto& vert : pl->vertlist) {
                    if (vert) {
                        v.push_back({{vert->x, vert->y}, vert->bulge});
                    }
                }
                const Ring pr = bulgeRing(v, true);
                r.insert(r.end(), pr.begin(), pr.end());
                break;
            }
            default:
                break;
            }
        }
        return r;
    }
};

// ---------------------------------------------------------------------------
// Flattening

struct Inherited {
    std::string layer;   // empty at model level
    Rgb byBlock{255, 255, 255};
};

class Flattener {
public:
    Flattener(const Collector& c, const LoadOptions& o, Scene& s)
        : m_c(c), m_options(o), m_scene(s) {}

    void run(const Container& root) { flatten(root, Affine{}, Inherited{}, 0); }

private:
    const Collector& m_c;
    const LoadOptions& m_options;
    Scene& m_scene;
    std::size_t m_points = 0;

    bool budgetLeft() {
        if (m_points >= m_options.maxPoints) {
            m_scene.truncated = true;
            return false;
        }
        return true;
    }

    const LayerInfo* layerOf(const std::string& layer) const {
        const auto it = m_c.layers.find(layer);
        return it == m_c.layers.end() ? nullptr : &it->second;
    }

    /** Entities on layer 0 inside a block take the layer of the insert. */
    std::string effectiveLayer(const Style& s, const Inherited& in) const {
        return (s.layer == "0" && !in.layer.empty()) ? in.layer : s.layer;
    }

    bool visible(const std::string& layer) const {
        const LayerInfo* info = layerOf(layer);
        return info == nullptr || info->visible;
    }

    Rgb colorOf(const Style& s, const std::string& layer, const Inherited& in) const {
        if (s.rgb >= 0) {
            return packedToRgb(s.rgb);
        }
        if (s.aci == DRW::ColorByBlock) {
            return in.byBlock;
        }
        if (s.aci == DRW::ColorByLayer || s.aci < 0) {
            const LayerInfo* info = layerOf(layer);
            if (info == nullptr) {
                return aciToRgb(7);
            }
            return info->rgb >= 0 ? packedToRgb(info->rgb) : aciToRgb(info->aci);
        }
        return aciToRgb(s.aci);
    }

    void flatten(const Container& c, const Affine& xf, const Inherited& in, int depth) {
        for (const Shape& shape : c.shapes) {
            if (!budgetLeft()) {
                return;
            }
            const std::string layer = effectiveLayer(shape.style, in);
            if (!visible(layer)) {
                continue;
            }
            FlatPath p;
            p.color = colorOf(shape.style, layer, in);
            p.fill = shape.fill;
            p.alpha = shape.alpha;
            p.closed = shape.closed;
            p.rings.reserve(shape.rings.size());
            for (const Ring& ring : shape.rings) {
                Ring mapped;
                mapped.reserve(ring.size());
                for (const Point& pt : ring) {
                    const Point w = xf.map(pt);
                    if (!std::isfinite(w.x) || !std::isfinite(w.y)) {
                        continue;
                    }
                    mapped.push_back(w);
                    m_scene.bounds.add(w);
                }
                m_points += mapped.size();
                if (!mapped.empty()) {
                    p.rings.push_back(std::move(mapped));
                }
            }
            if (!p.rings.empty()) {
                m_scene.paths.push_back(std::move(p));
            }
        }

        for (const TextItem& item : c.texts) {
            if (!budgetLeft()) {
                return;
            }
            const std::string layer = effectiveLayer(item.style, in);
            if (!visible(layer)) {
                continue;
            }
            FlatText t = item.text;
            t.color = colorOf(item.style, layer, in);
            const Point dirX = xf.mapVector({std::cos(t.angle), std::sin(t.angle)});
            const Point dirY = xf.mapVector({-std::sin(t.angle), std::cos(t.angle)});
            const double lx = length(dirX);
            const double ly = length(dirY);
            if (lx <= 0.0 || ly <= 0.0) {
                continue;
            }
            t.at = xf.map(t.at);
            t.angle = std::atan2(dirX.y, dirX.x);
            t.height *= ly;
            t.widthFactor *= lx / ly;
            if (xf.mirrored()) {
                t.mirrorX = !t.mirrorX;
            }
            addTextBounds(t);
            m_points += 4;
            m_scene.texts.push_back(std::move(t));
        }

        if (depth >= m_options.maxInsertDepth) {
            return;
        }
        for (const InsertItem& ins : c.inserts) {
            if (!budgetLeft()) {
                return;
            }
            const auto it = m_c.blocks.find(ins.block);
            if (it == m_c.blocks.end() || it->second.empty()) {
                continue;
            }
            const std::string layer = effectiveLayer(ins.style, in);
            if (!visible(layer)) {
                continue;
            }
            Inherited child;
            child.layer = layer;
            child.byBlock = colorOf(ins.style, layer, in);

            const Container& block = it->second;
            const Affine local = Affine::rotate(ins.angle) * Affine::scale(ins.sx, ins.sy)
                                 * Affine::translate(-block.base.x, -block.base.y);
            const Affine mirror = ins.mirrorX ? Affine::scale(-1.0, 1.0) : Affine{};
            for (int row = 0; row < ins.rows; ++row) {
                for (int col = 0; col < ins.cols; ++col) {
                    const Point offset = Affine::rotate(ins.angle).map(
                        {col * ins.colSpace, row * ins.rowSpace});
                    const Affine placed = Affine::translate(ins.at.x, ins.at.y) * mirror
                                          * Affine::translate(offset.x, offset.y) * local;
                    flatten(block, xf * placed, child, depth + 1);
                    if (!budgetLeft()) {
                        return;
                    }
                }
            }
        }
    }

    void addTextBounds(const FlatText& t) {
        std::size_t glyphs = 0;
        for (unsigned char ch : t.utf8) {
            if ((ch & 0xC0) != 0x80) {
                ++glyphs;
            }
        }
        const double w = 0.8 * t.height * t.widthFactor * static_cast<double>(glyphs);
        const double h = t.height;
        double x0 = 0.0;
        if (t.hAlign == 1) {
            x0 = -w / 2.0;
        } else if (t.hAlign == 2) {
            x0 = -w;
        }
        double y0 = 0.0;
        if (t.vAlign == 2) {
            y0 = -h / 2.0;
        } else if (t.vAlign == 3) {
            y0 = -h;
        }
        const Affine place = Affine::translate(t.at.x, t.at.y) * Affine::rotate(t.angle);
        for (const Point& corner : {Point{x0, y0}, Point{x0 + w, y0}, Point{x0, y0 + h},
                                    Point{x0 + w, y0 + h}}) {
            m_scene.bounds.add(place.map(corner));
        }
    }
};

bool startsWith(const std::uint8_t* data, std::size_t size, const char* prefix) {
    const std::size_t n = std::strlen(prefix);
    return size >= n && std::memcmp(data, prefix, n) == 0;
}

bool finish(const Collector& c, const LoadOptions& options, Scene& out) {
    out = Scene{};
    Flattener f(c, options, out);
    f.run(c.model);
    if (out.empty()) {
        // Nothing in model space: show the paper-space layout instead.
        out = Scene{};
        Flattener paper(c, options, out);
        paper.run(c.paper);
    }
    return true;
}

} // namespace

bool loadScene(const std::uint8_t* data, std::size_t size, Scene& out,
               const LoadOptions& options, const std::string& tempDir) {
    out = Scene{};
    if (data == nullptr || size == 0) {
        return false;
    }
    try {
        Collector collector(options);
        bool parsed = false;
        if (startsWith(data, size, "AC1") || startsWith(data, size, "AC2")) {
            dwgR reader("");
            parsed = reader.readBuffer(data, size, &collector, true);
        } else if (startsWith(data, size, "AutoCAD Binary DXF")) {
            // libdxfrw reads binary DXF only from a file.
            if (tempDir.empty()) {
                return false;
            }
            std::error_code ec;
            const std::filesystem::path dir = std::filesystem::u8path(tempDir);
            std::filesystem::path tmp;
            for (int attempt = 0; attempt < 16; ++attempt) {
                std::random_device rd;
                const unsigned long long id = (static_cast<unsigned long long>(rd()) << 32) ^ rd();
                tmp = dir / ("lcthumb-" + std::to_string(id) + ".dxf");
                if (!std::filesystem::exists(tmp, ec)) {
                    break;
                }
            }
            {
                std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
                if (!f) {
                    return false;
                }
                f.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(size));
                if (!f) {
                    f.close();
                    std::filesystem::remove(tmp, ec);
                    return false;
                }
            }
            {
                dxfRW reader(tmp.u8string().c_str());
                parsed = reader.read(&collector, true);
            }
            std::filesystem::remove(tmp, ec);
        } else {
            std::string content(reinterpret_cast<const char*>(data), size);
            dxfRW reader("");
            parsed = reader.readAscii(&collector, true, content);
        }
        // A partly broken file can still be worth a picture.
        if (!parsed && collector.model.empty() && collector.paper.empty()) {
            return false;
        }
        return finish(collector, options, out);
    } catch (...) {
        out = Scene{};
        return false;
    }
}

bool loadSceneFromFile(const std::string& path, Scene& out, const LoadOptions& options) {
    out = Scene{};
    std::ifstream f(std::filesystem::u8path(path), std::ios::binary);
    if (!f) {
        return false;
    }
    std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(f)),
                                    std::istreambuf_iterator<char>());
    std::error_code ec;
    const std::string temp = std::filesystem::temp_directory_path(ec).u8string();
    return loadScene(bytes.data(), bytes.size(), out, options, temp);
}

} // namespace lc_thumb
