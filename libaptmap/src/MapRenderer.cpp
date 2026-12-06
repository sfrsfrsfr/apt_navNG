#include "aptmap/MapRenderer.h"

#include "aptmap/LabelLayout.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <string>
#include <vector>

namespace aptmap {

MapStyle MapStyle::dark()
{
    MapStyle s;
    s.background = IM_COL32(18, 24, 30, 255);
    s.boundary = IM_COL32(40, 52, 44, 255);
    s.hard = IM_COL32(78, 84, 92, 255);
    s.soft = IM_COL32(58, 82, 52, 255);
    s.water = IM_COL32(38, 70, 110, 255);
    s.transparentOutline = IM_COL32(90, 96, 104, 120);
    s.runway = IM_COL32(128, 132, 140, 255);
    s.runwayShoulder = IM_COL32(104, 108, 116, 255); // between runway and pavements
    s.runwaySoft = IM_COL32(70, 98, 60, 255);
    s.runwayWater = IM_COL32(50, 90, 140, 200);
    s.runwayMarking = IM_COL32(235, 235, 235, 255);
    s.centreline = IM_COL32(240, 200, 40, 255);
    s.edge = IM_COL32(200, 170, 40, 200);
    s.runwayHold = IM_COL32(240, 60, 50, 255);
    s.otherHold = IM_COL32(245, 140, 40, 255);
    s.white = IM_COL32(220, 220, 220, 200);
    s.otherLine = IM_COL32(200, 170, 40, 160);
    s.lineRed = IM_COL32(225, 50, 45, 230);
    s.lineOrange = IM_COL32(245, 150, 40, 230);
    s.lineBlue = IM_COL32(60, 130, 255, 230);
    s.lineGreen = IM_COL32(60, 200, 90, 230);
    s.taxiEdge = IM_COL32(80, 200, 255, 200);
    s.taxiEdgeRunway = IM_COL32(255, 255, 255, 120);
    s.taxiEdgeActive = IM_COL32(255, 80, 80, 220);
    s.edgeLightBlue = IM_COL32(70, 140, 255, 255);
    s.edgeLightRed = IM_COL32(255, 70, 60, 255);
    s.startup = IM_COL32(120, 220, 255, 255);          // light blue: no operation type
    s.startupAirline = IM_COL32(100, 225, 120, 255);   // green
    s.startupCargo = IM_COL32(175, 150, 255, 255);     // violet
    s.startupGA = IM_COL32(240, 110, 220, 255);        // magenta
    s.startupMilitary = IM_COL32(255, 90, 80, 255);    // red
    s.parkingLabelBackground = IM_COL32(88, 92, 100, 255); // grey, lighter than pavements
    s.aircraft = IM_COL32(255, 72, 60, 255);        // red, lit half
    s.aircraftShade = IM_COL32(168, 18, 18, 255);   // red, shaded half
    s.aircraftOutline = IM_COL32(70, 0, 0, 255);
    s.traffic = IM_COL32(90, 165, 255, 255);         // other aircraft: blue, lit half
    s.trafficShade = IM_COL32(28, 92, 200, 255);     // shaded half
    s.trafficOutline = IM_COL32(8, 24, 64, 255);
    s.trafficAir = IM_COL32(160, 220, 255, 255);     // in the air: lighter, slightly cyan
    s.trafficAirShade = IM_COL32(80, 160, 225, 255);
    s.route = IM_COL32(255, 40, 200, 255);           // taxi route: navigation magenta
    s.routeOutline = IM_COL32(20, 0, 20, 230);
    s.labelBackground = IM_COL32(10, 14, 18, 210);
    s.labelText = IM_COL32(255, 220, 60, 255);
    s.runwayLabelText = IM_COL32(255, 255, 255, 255);
    s.compassNorth = IM_COL32(240, 240, 240, 255);       // north half: white, lit side
    s.compassNorthShade = IM_COL32(160, 164, 170, 255);  // shaded side
    s.compassSouth = IM_COL32(80, 84, 92, 255);          // south half: dark grey
    return s;
}

MapStyle MapStyle::overlay()
{
    MapStyle s = dark();
    s.background = IM_COL32(0, 0, 0, 255);          // opaque black
    s.boundary = IM_COL32(70, 78, 70, 255);
    s.hard = IM_COL32(64, 68, 74, 255);             // pavements: mid grey
    s.soft = IM_COL32(60, 88, 52, 255);
    s.water = IM_COL32(40, 76, 124, 255);
    s.transparentOutline = IM_COL32(70, 74, 80, 255);
    s.runway = IM_COL32(40, 42, 47, 255);           // runways: dark grey (darker than pavements)
    s.runwayShoulder = IM_COL32(52, 55, 60, 255);   // shoulders: between runway and pavements
    s.runwaySoft = IM_COL32(70, 98, 60, 255);
    s.runwayWater = IM_COL32(50, 90, 140, 255);
    s.labelBackground = IM_COL32(24, 26, 30, 255);  // opaque label boxes
    return s;
}

namespace {

ImU32 withAlpha(ImU32 col, float opacity)
{
    const auto a = static_cast<ImU32>(std::clamp(opacity, 0.0f, 1.0f) * 255.0f + 0.5f);
    return (col & ~IM_COL32_A_MASK) | (a << IM_COL32_A_SHIFT);
}

} // namespace

MapStyle MapStyle::withOpacity(float bg, float surfaces) const
{
    MapStyle s = *this;
    s.background = withAlpha(s.background, bg);
    for (ImU32 *c : {&s.hard, &s.soft, &s.water, &s.runway, &s.runwayShoulder, &s.runwaySoft, &s.runwayWater, &s.labelBackground}) {
        *c = withAlpha(*c, surfaces);
    }
    return s;
}

namespace {

constexpr float kDeg = std::numbers::pi_v<float> / 180.0f;

// Precomputed local -> screen transform for one frame.
struct Xform {
    ImVec2 origin;
    float  c, s, inv, cx, cy, mx, my;

    Xform(const Camera &cam, ImVec2 o, ImVec2 size)
        : origin(o),
          c(static_cast<float>(std::cos(cam.headingUpDeg * kDeg))),
          s(static_cast<float>(std::sin(cam.headingUpDeg * kDeg))),
          inv(static_cast<float>(1.0 / cam.metresPerPixel)),
          cx(o.x + size.x * 0.5f), cy(o.y + size.y * 0.5f), mx(cam.centre.x), my(cam.centre.y)
    {
    }

    ImVec2 operator()(Vec2 p) const
    {
        const float dx = p.x - mx, dy = p.y - my;
        return {cx + (dx * c - dy * s) * inv, cy - (dx * s + dy * c) * inv};
    }
};

void fillMesh(ImDrawList &dl, const Mesh &mesh, const Xform &x, ImU32 col)
{
    if (mesh.indices.empty()) {
        return;
    }
    const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    const auto base = dl._VtxCurrentIdx;
    dl.PrimReserve(static_cast<int>(mesh.indices.size()), static_cast<int>(mesh.vertices.size()));
    for (Vec2 v : mesh.vertices) {
        dl.PrimWriteVtx(x(v), uv, col);
    }
    for (auto i : mesh.indices) {
        dl.PrimWriteIdx(static_cast<ImDrawIdx>(base + i));
    }
}

// Points closer than this to the previously kept one are dropped: curves are
// flattened at 2 m, which is far below a pixel when zoomed out.
constexpr float kMinPointSpacingPx = 0.75f;

void polyline(ImDrawList &dl, std::vector<ImVec2> &buf, const std::vector<Vec2> &pts, const Xform &x, ImU32 col,
              float thickness, bool closed = false)
{
    if (pts.size() < 2) {
        return;
    }
    constexpr float min2 = kMinPointSpacingPx * kMinPointSpacingPx;
    buf.clear();
    buf.push_back(x(pts.front()));
    for (std::size_t i = 1; i + 1 < pts.size(); ++i) {
        const ImVec2 p = x(pts[i]);
        const float dx = p.x - buf.back().x, dy = p.y - buf.back().y;
        if (dx * dx + dy * dy >= min2) {
            buf.push_back(p);
        }
    }
    buf.push_back(x(pts.back())); // always keep the end point
    dl.AddPolyline(buf.data(), static_cast<int>(buf.size()), col, closed ? ImDrawFlags_Closed : 0, thickness);
}

ImU32 lineColour(LineClass c, const MapStyle &st)
{
    switch (c) {
    case LineClass::Centreline: return st.centreline;
    case LineClass::Edge:       return st.edge;
    case LineClass::RunwayHold: return st.runwayHold;
    case LineClass::OtherHold:  return st.otherHold;
    case LineClass::White:      return st.white;
    case LineClass::Red:        return st.lineRed;
    case LineClass::Orange:     return st.lineOrange;
    case LineClass::Blue:       return st.lineBlue;
    case LineClass::Green:      return st.lineGreen;
    case LineClass::Other:      break;
    }
    return st.otherLine;
}

// Greedy label placement (LabelLayout): a label is drawn only if its box
// overlaps no box drawn before it (earlier calls have priority).
class LabelPlacer {
public:
    LabelPlacer(ImDrawList &dl, ImFont *font, float size, ImVec2 vmin, ImVec2 vmax, const MapStyle &st)
        : dl_(dl), font_(font), size_(size), vmin_(vmin), vmax_(vmax), st_(st), layout_(size)
    {
    }

    bool place(ImVec2 centre, const std::string &text, ImU32 textCol)
    {
        if (text.empty()) {
            return false;
        }
        const ImVec2 ts = font_->CalcTextSizeA(size_, FLT_MAX, 0.0f, text.c_str());
        const LabelBox b = layout_.box({centre.x, centre.y}, {ts.x, ts.y});
        if (b.max.x < vmin_.x || b.max.y < vmin_.y || b.min.x > vmax_.x || b.min.y > vmax_.y) {
            return false; // off screen; not counted
        }
        if (!layout_.tryPlace(b)) {
            ++stats.labelsHidden;
            return false;
        }
        const Vec2 pad = layout_.padding();
        dl_.AddRectFilled({b.min.x, b.min.y}, {b.max.x, b.max.y}, st_.labelBackground, size_ * 0.2f);
        dl_.AddText(font_, size_, {b.min.x + pad.x, b.min.y + pad.y}, textCol, text.c_str());
        ++stats.labelsDrawn;
        return true;
    }

    DrawStats stats;

private:
    ImDrawList     &dl_;
    ImFont         *font_;
    float           size_;
    ImVec2          vmin_, vmax_;
    const MapStyle &st_;
    LabelLayout     layout_;
};

} // namespace

DrawStats drawMap(ImDrawList &dl, const MapGeometry &g, const Camera &cam, ImVec2 origin, ImVec2 size,
                  const MapLayers &layers, const MapStyle &st, const std::optional<AircraftMarker> &aircraft,
                  std::span<const AircraftMarker> traffic, std::span<const Vec2> route,
                  std::span<const Vec2> openTaxiway,
                  ImFont *font, float fontSize)
{
    if (!font) {
        font = ImGui::GetFont();
    }
    if (fontSize <= 0.0f) {
        fontSize = ImGui::GetFontSize();
    }

    const ImVec2 vmax{origin.x + size.x, origin.y + size.y};
    dl.PushClipRect(origin, vmax, true);
    dl.AddRectFilled(origin, vmax, st.background, st.cornerRadius);

    const Xform x(cam, origin, size);
    const auto mpp = static_cast<float>(cam.metresPerPixel);
    // Thickness in pixels for a feature that is `metres` wide, with limits.
    auto px = [mpp](float metres, float minPx, float maxPx) { return std::clamp(metres / mpp, minPx, maxPx); };
    std::vector<ImVec2> buf;

    // Visible area in local metres (bounding box of the possibly rotated
    // viewport), with a margin for line widths, symbols and labels. Shapes
    // outside it are skipped entirely.
    Bounds view;
    {
        const Vec2 vs{size.x, size.y};
        for (Vec2 corner : {Vec2{0, 0}, Vec2{size.x, 0}, Vec2{0, size.y}, Vec2{size.x, size.y}}) {
            view.add(cam.toLocal(corner, vs));
        }
        const float margin = 60.0f * mpp;
        view.min = view.min - Vec2{margin, margin};
        view.max = view.max + Vec2{margin, margin};
    }
    auto cornersVisible = [&view](const std::array<Vec2, 4> &c) {
        Bounds b;
        for (Vec2 p : c) {
            b.add(p);
        }
        return view.intersects(b);
    };

    if (layers.boundary) {
        for (const auto &ring : g.boundaries) {
            if (view.intersects(ring.bounds)) {
                polyline(dl, buf, ring.points, x, st.boundary, 1.5f);
            }
        }
    }

    if (layers.pavements) {
        // Coarse meshes (8 m curve steps) are indistinguishable once a pixel is half a metre
        const bool coarse = mpp >= 0.5f;
        for (const auto &a : g.pavements) {
            if (!view.intersects(a.bounds)) {
                continue;
            }
            if (a.surface == SurfaceClass::Transparent) {
                for (const auto &o : a.outlines) {
                    polyline(dl, buf, o, x, st.transparentOutline, 1.0f, true);
                }
                continue;
            }
            const ImU32 col = a.surface == SurfaceClass::Soft    ? st.soft
                              : a.surface == SurfaceClass::Water ? st.water
                                                                 : st.hard;
            fillMesh(dl, coarse && !a.coarseMesh.indices.empty() ? a.coarseMesh : a.mesh, x, col);
            for (const auto &o : a.outlines) {
                polyline(dl, buf, o, x, col, 1.0f, true); // anti-aliased edge for the unsmoothed fill
            }
        }
    }

    if (layers.runways) {
        for (const auto &r : g.runways) {
            const ImU32 col = r.surface == SurfaceClass::Water  ? st.runwayWater
                              : r.surface == SurfaceClass::Soft ? st.runwaySoft
                                                                : st.runway;
            if (r.shoulderM > 0.0f) {
                for (const auto &sh : r.shoulders) {
                    if (cornersVisible(sh)) {
                        dl.AddQuadFilled(x(sh[0]), x(sh[1]), x(sh[2]), x(sh[3]), st.runwayShoulder);
                    }
                }
            }
            // Blast pads: the runway's surface, yellow chevrons pointing at the
            // runway once it is wide enough on screen (every 30 m, 45 degrees)
            for (std::size_t i = 0; i < 2; ++i) {
                const auto &pad = r.blastPads[i];
                const float len = r.blastPadM[i];
                if (len <= 0.0f || !cornersVisible(pad)) {
                    continue;
                }
                dl.AddQuadFilled(x(pad[0]), x(pad[1]), x(pad[2]), x(pad[3]), col);
                if (r.surface != SurfaceClass::Hard || r.widthM / mpp <= 6.0f) {
                    continue;
                }
                const Vec2 u = (r.outerEnd(i) - r.ends[i]) * (1.0f / len);
                const Vec2 q{-u.y, u.x};
                const float half = r.widthM * 0.4f;
                for (float t = 10.0f; t < len - 5.0f; t += 30.0f) {
                    const float t1 = std::min(t + half, len);
                    const Vec2 apex = r.ends[i] + u * t;
                    const float w = px(0.9f, 1.0f, 3.0f);
                    dl.AddLine(x(apex), x(r.ends[i] + u * t1 + q * (t1 - t)), st.centreline, w);
                    dl.AddLine(x(apex), x(r.ends[i] + u * t1 - q * (t1 - t)), st.centreline, w);
                }
            }
            if (!cornersVisible(r.corners)) {
                continue;
            }
            const ImVec2 c0 = x(r.corners[0]), c1 = x(r.corners[1]), c2 = x(r.corners[2]), c3 = x(r.corners[3]);
            dl.AddQuadFilled(c0, c1, c2, c3, col);
            if (r.surface == SurfaceClass::Hard && r.widthM / mpp > 6.0f) {
                // Once the runway is wide enough on screen: dashed centreline
                // between the landing thresholds; a displaced threshold gets a
                // bar across the runway and arrows along the centreline in
                // front of it, pointing at it (every 40 m)
                const Vec2 a = r.threshold(0);
                const Vec2 d = r.threshold(1) - a;
                const float w = px(0.9f, 1.0f, 3.0f);
                const int dashes = std::max(1, static_cast<int>(length(d) / 60.0f));
                for (int i = 0; i < dashes; i += 1) {
                    const float t0 = (static_cast<float>(i) + 0.2f) / static_cast<float>(dashes);
                    const float t1 = (static_cast<float>(i) + 0.7f) / static_cast<float>(dashes);
                    dl.AddLine(x(a + d * t0), x(a + d * t1), st.runwayMarking, w);
                }
                const Vec2 u = (r.ends[1] - r.ends[0]) * (1.0f / std::max(r.lengthM, 1.0f));
                const Vec2 q{-u.y, u.x};
                const float half = r.widthM * 0.5f;
                for (std::size_t e = 0; e < 2; ++e) {
                    const float disp = r.displacedM[e];
                    if (disp <= 0.0f) {
                        continue;
                    }
                    const Vec2 in = e == 0 ? u : u * -1.0f; // towards the threshold
                    const Vec2 t = r.threshold(e);
                    dl.AddLine(x(t + q * half), x(t - q * half), st.runwayMarking, px(3.0f, 1.5f, 8.0f));
                    for (float s = 10.0f; s + 15.0f <= disp - 5.0f; s += 40.0f) {
                        const Vec2 tail = r.ends[e] + in * s;
                        const Vec2 tip = r.ends[e] + in * std::min(s + 25.0f, disp - 5.0f);
                        dl.AddLine(x(tail), x(tip), st.runwayMarking, w);
                        const Vec2 back = tip - in * 6.0f;
                        dl.AddLine(x(back + q * 3.0f), x(tip), st.runwayMarking, w);
                        dl.AddLine(x(back - q * 3.0f), x(tip), st.runwayMarking, w);
                    }
                }
            }
        }
        for (const auto &h : g.helipads) {
            if (!cornersVisible(h.corners)) {
                continue;
            }
            dl.AddQuadFilled(x(h.corners[0]), x(h.corners[1]), x(h.corners[2]), x(h.corners[3]), st.runway);
            dl.AddQuad(x(h.corners[0]), x(h.corners[1]), x(h.corners[2]), x(h.corners[3]), st.runwayMarking, 1.0f);
        }
    }

    if (layers.taxiLines || layers.otherLines) {
        for (const auto &l : g.lines) {
            if (!(l.taxi ? layers.taxiLines : layers.otherLines) || !view.intersects(l.bounds)) {
                continue;
            }
            // Real painted width, with a floor so lines stay visible zoomed out:
            // wide lines (taxi hatch) keep up to 2 px there, holds 1.5 m / 1.5 px
            // (exaggerated: they matter more than their paint width suggests).
            const bool hold = l.cls == LineClass::RunwayHold || l.cls == LineClass::OtherHold;
            const float minPx = hold ? 1.5f : 1.0f + std::clamp((l.widthM - 0.2f) / 0.9f, 0.0f, 1.0f);
            const float metres = hold ? std::max(l.widthM, 1.5f) : l.widthM;
            polyline(dl, buf, linePointsFor(l, mpp), x, lineColour(l.cls, st), px(metres, minPx, 8.0f));
        }
    }

    // Taxiway edge lights: a dot every kEdgeLightSpacingM along each lit line
    // (X-Plane gives no spacing; real ones stand up to ~60 m apart)
    if (layers.edgeLights && mpp < 4.0f) {
        constexpr float kEdgeLightSpacingM = 30.0f;
        const float r = std::clamp(1.2f / mpp, 1.6f, 3.5f);
        for (const auto &l : g.edgeLights) {
            if (!view.intersects(l.bounds)) {
                continue;
            }
            const ImU32 col = l.colour == EdgeLight::Red ? st.edgeLightRed : st.edgeLightBlue;
            float next = 0.0f; // distance along the line to the next light
            for (std::size_t i = 0; i + 1 < l.points.size(); ++i) {
                const Vec2 a = l.points[i], b = l.points[i + 1];
                const float seg = length(b - a);
                while (next <= seg) {
                    const float t = seg > 0.0f ? next / seg : 0.0f;
                    dl.AddCircleFilled(x(a + (b - a) * t), r, col, 8);
                    next += kEdgeLightSpacingM;
                }
                next -= seg;
            }
        }
    }

    // Taxiway labels drawn later at this scale (the same choice as below):
    // one-way arrows keep clear of their boxes
    const bool taxiwayNames = layers.taxiwayLabels && mpp < 20.0f;
    auto taxiwayLabelVisible = [&](const Label &l) { return view.contains(l.pos) && taxiwayLabelShown(l, mpp); };

    if (layers.taxiNetwork) {
        std::vector<LabelBox> nameBoxes;
        if (taxiwayNames) {
            const LabelLayout boxLayout(fontSize);
            for (const auto &l : g.taxiwayLabels) {
                if (taxiwayLabelVisible(l)) {
                    const ImVec2 p = x(l.pos);
                    const ImVec2 ts = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, l.text.c_str());
                    nameBoxes.push_back(boxLayout.box({p.x, p.y}, {ts.x, ts.y}));
                }
            }
        }
        for (const auto &e : g.taxiEdges) {
            Bounds b;
            b.add(e.a);
            b.add(e.b);
            if (!view.intersects(b)) {
                continue;
            }
            const ImU32 col = e.isRunway ? st.taxiEdgeRunway : e.inActiveZone ? st.taxiEdgeActive : st.taxiEdge;
            const ImVec2 pa = x(e.a), pb = x(e.b);
            dl.AddLine(pa, pb, col, 1.5f);
            // One-way: arrowhead pointing the allowed way (a -> b), at the middle
            // or the nearest spot clear of taxiway names, on segments long
            // enough on screen to carry it
            const float dx = pb.x - pa.x, dy = pb.y - pa.y, len = std::sqrt(dx * dx + dy * dy);
            constexpr float kLen = 9.0f, kHalfWidth = 4.5f;
            if (!e.oneWay || len < 18.0f) {
                continue;
            }
            const auto t = clearArrowPosition({pa.x, pa.y}, {pb.x, pb.y}, kLen, nameBoxes);
            if (!t) {
                continue; // covered by names along its whole length
            }
            const ImVec2 f{dx / len, dy / len}, s{-f.y, f.x};
            const ImVec2 m{pa.x + dx * *t, pa.y + dy * *t};
            const ImVec2 tip{m.x + f.x * kLen * 0.5f, m.y + f.y * kLen * 0.5f};
            const ImVec2 l{m.x - f.x * kLen * 0.5f + s.x * kHalfWidth, m.y - f.y * kLen * 0.5f + s.y * kHalfWidth};
            const ImVec2 r{m.x - f.x * kLen * 0.5f - s.x * kHalfWidth, m.y - f.y * kLen * 0.5f - s.y * kHalfWidth};
            dl.AddTriangleFilled(tip, l, r, col | IM_COL32_A_MASK);
        }
    }

    if (layers.startups && mpp < kParkingMaxMetresPerPixel) {
        const bool arrows = mpp < kParkingArrowMaxMetresPerPixel;
        const float len = parkingSymbolPx(mpp);
        for (const auto &s : g.startups) {
            if (!view.contains(s.pos)) {
                continue;
            }
            const ImVec2 p = x(s.pos);
            if (!arrows) {
                dl.AddCircleFilled(p, len * 0.5f, parkingColour(st, s.use), 8); // zoomed out: dot
                continue;
            }
            // Small arrow pointing in the parking heading
            const float h = (s.headingDeg - static_cast<float>(cam.headingUpDeg)) * kDeg;
            const ImVec2 fwd{std::sin(h), -std::cos(h)};
            const ImVec2 side{-fwd.y, fwd.x};
            const ImVec2 tip{p.x + fwd.x * len * 0.6f, p.y + fwd.y * len * 0.6f};
            const ImVec2 l{p.x - fwd.x * len * 0.4f + side.x * len * 0.3f, p.y - fwd.y * len * 0.4f + side.y * len * 0.3f};
            const ImVec2 r{p.x - fwd.x * len * 0.4f - side.x * len * 0.3f, p.y - fwd.y * len * 0.4f - side.y * len * 0.3f};
            dl.AddTriangle(tip, l, r, parkingColour(st, s.use), 1.2f);
        }
    }

    // Aircraft symbol: arrow split along the centreline into a lit left half and
    // a shaded right half ("3D" ridge), with a dark edge.
    auto drawAircraft = [&](const AircraftMarker &a, ImU32 lit, ImU32 shade, ImU32 edge) {
        const float len = aircraftSymbolPx(a, cam.metresPerPixel);
        const float h = (a.headingDeg - static_cast<float>(cam.headingUpDeg)) * kDeg;
        const ImVec2 p = x(a.pos);
        const ImVec2 f{std::sin(h), -std::cos(h)}, sd{-f.y, f.x};
        auto at = [&](float u, float v) { return ImVec2{p.x + f.x * u * len + sd.x * v * len, p.y + f.y * u * len + sd.y * v * len}; };
        dl.AddTriangleFilled(at(0.5f, 0), at(-0.3f, 0), at(-0.5f, -0.35f), lit);
        dl.AddTriangleFilled(at(0.5f, 0), at(-0.5f, 0.35f), at(-0.3f, 0), shade);
        const ImVec2 outline[] = {at(0.5f, 0), at(-0.5f, 0.35f), at(-0.3f, 0), at(-0.5f, -0.35f)};
        dl.AddPolyline(outline, 4, edge, ImDrawFlags_Closed, 1.0f);
    };
    // Labels, highest priority first
    LabelPlacer labels(dl, font, fontSize, origin, vmax, st);
    if (layers.runways && layers.runwayLabels) {
        for (const auto &r : g.runways) {
            const ImVec2 s0 = x(r.outerEnd(0)), s1 = x(r.outerEnd(1)); // beyond the blast pads
            float dx = s1.x - s0.x, dy = s1.y - s0.y;
            const float len = std::sqrt(dx * dx + dy * dy);
            if (len < 1.0f) {
                continue;
            }
            dx /= len;
            dy /= len;
            const float off = runwayLabelOffset(fontSize);
            labels.place({s0.x - dx * off, s0.y - dy * off}, r.names[0], st.runwayLabelText);
            labels.place({s1.x + dx * off, s1.y + dy * off}, r.names[1], st.runwayLabelText);
        }
        for (const auto &h : g.helipads) {
            labels.place(x(h.centre), h.name, st.runwayLabelText);
        }
    }
    // Overlap avoidance keeps this readable, so names stay on even for small windows
    if (taxiwayNames) {
        for (const auto &l : g.taxiwayLabels) {
            if (taxiwayLabelVisible(l)) {
                labels.place(x(l.pos), l.text, st.labelText);
            }
        }
    }
    if (layers.startups && layers.startupLabels && mpp < 1.0f) {
        for (const auto &s : g.startups) {
            if (!view.contains(s.pos)) {
                continue;
            }
            const ImVec2 p = x(s.pos);
            labels.place({p.x, p.y + fontSize * 1.1f}, s.name, parkingColour(st, s.use));
        }
    }

    // Manual route being entered: its last taxiway, whole (TaxiRoute::openTaxiway)
    for (std::size_t i = 0; i + 1 < openTaxiway.size(); i += 2) {
        dl.AddLine(x(openTaxiway[i]), x(openTaxiway[i + 1]), st.routeOutline, 7.0f);
    }
    for (std::size_t i = 0; i + 1 < openTaxiway.size(); i += 2) {
        const ImVec2 a = x(openTaxiway[i]), b = x(openTaxiway[i + 1]);
        dl.AddLine(a, b, st.route, 4.0f);
        dl.AddCircleFilled(a, 2.0f, st.route, 8); // round joints
        dl.AddCircleFilled(b, 2.0f, st.route, 8);
    }

    // Planned taxi route: above the map and its labels, below the aircraft
    if (route.size() >= 2) {
        buf.clear();
        for (const Vec2 p : route) {
            buf.push_back(x(p));
        }
        const int n = static_cast<int>(buf.size());
        dl.AddPolyline(buf.data(), n, st.routeOutline, ImDrawFlags_None, 7.0f);
        dl.AddPolyline(buf.data(), n, st.route, ImDrawFlags_None, 4.0f);
        dl.AddCircleFilled(buf.back(), 5.0f, st.route, 16); // destination end
    }

    // Aircraft last, so labels never hide them; other aircraft before the
    // user aircraft, which is always on top.
    if (layers.traffic) {
        // On the ground first, then those in the air (above them)
        for (const bool air : {false, true}) {
            for (const auto &t : traffic) {
                if (t.airborne == air && view.contains(t.pos)) {
                    drawAircraft(t, air ? st.trafficAir : st.traffic, air ? st.trafficAirShade : st.trafficShade,
                                 st.trafficOutline);
                }
            }
        }
    }
    if (aircraft) {
        drawAircraft(*aircraft, st.aircraft, st.aircraftShade, st.aircraftOutline);
    }

    dl.PopClipRect();
    return labels.stats;
}

void drawDestinationMarker(ImDrawList &dl, const MapStyle &style, ImVec2 at, const std::string &name, ImU32 colour,
                           ImVec2 origin, ImVec2 size)
{
    const float r = 9.0f;
    dl.AddCircle(at, r + 1.5f, IM_COL32(0, 0, 0, 220), 24, 4.0f);
    dl.AddCircle(at, r, colour, 24, 2.5f);
    drawHoverLabel(dl, name, at, 2.0f * r + 4.0f, {colour, style.parkingLabelBackground, colour}, origin, size);
}

ImU32 destinationColour(const MapStyle &style, const MapGeometry &g, const Destination &d)
{
    if (d.kind == Destination::Kind::Runway) {
        return style.runwayLabelText;
    }
    return parkingColour(style, g.startups[static_cast<std::size_t>(d.index)].use);
}

ImU32 parkingColour(const MapStyle &style, ParkingUse use)
{
    switch (use) {
    case ParkingUse::GeneralAviation: return style.startupGA;
    case ParkingUse::Airline:         return style.startupAirline;
    case ParkingUse::Cargo:           return style.startupCargo;
    case ParkingUse::Military:        return style.startupMilitary;
    case ParkingUse::Unknown:         break;
    }
    return style.startup;
}

void drawHoverLabel(ImDrawList &dl, const std::string &text, ImVec2 at, float symbolPx,
                    const HoverLabelColours &colours, ImVec2 origin, ImVec2 size)
{
    const float half = symbolPx * 0.5f;
    const ImVec2 ts = ImGui::CalcTextSize(text.c_str());
    const float padX = ImGui::GetFontSize() * 0.3f, padY = ImGui::GetFontSize() * 0.1f;
    const float w = ts.x + 2 * padX, h = ts.y + 2 * padY;
    float x0 = at.x - w * 0.5f, y0 = at.y - half - 4.0f - h;
    if (y0 < origin.y + 2.0f) {
        y0 = at.y + half + 4.0f; // no room above: below the symbol
    }
    x0 = std::clamp(x0, origin.x + 2.0f, std::max(origin.x + 2.0f, origin.x + size.x - w - 2.0f));
    y0 = std::clamp(y0, origin.y + 2.0f, std::max(origin.y + 2.0f, origin.y + size.y - h - 2.0f));
    // Opaque, whatever the map transparency
    dl.AddRectFilled({x0, y0}, {x0 + w, y0 + h}, colours.background | IM_COL32_A_MASK, padY * 2.0f);
    dl.AddRect({x0, y0}, {x0 + w, y0 + h}, colours.outline | IM_COL32_A_MASK, padY * 2.0f);
    dl.AddText({x0 + padX, y0 + padY}, colours.text | IM_COL32_A_MASK, text.c_str());
}

void drawScaleBar(ImDrawList &dl, const Camera &cam, ImVec2 origin, ImVec2 size, const MapStyle &st)
{
    // Largest 1/2/5 x 10^n metres that fits in ~120 px
    const double target = cam.metresPerPixel * 120.0;
    double step = std::pow(10.0, std::floor(std::log10(target)));
    for (double m : {5.0, 2.0, 1.0}) {
        if (step * m <= target) {
            step *= m;
            break;
        }
    }
    const auto w = static_cast<float>(step / cam.metresPerPixel);
    const float h = ImGui::GetFontSize();
    const ImVec2 a{origin.x + h, origin.y + size.y - h * 1.2f};
    const ImVec2 b{a.x + w, a.y};
    dl.AddLine(a, b, st.runwayMarking, 2.0f);
    dl.AddLine(a, {a.x, a.y - h * 0.4f}, st.runwayMarking, 2.0f);
    dl.AddLine(b, {b.x, b.y - h * 0.4f}, st.runwayMarking, 2.0f);
    char text[32];
    if (step >= 1000.0) {
        std::snprintf(text, sizeof text, "%g km", step / 1000.0);
    } else {
        std::snprintf(text, sizeof text, "%g m", step);
    }
    dl.AddText({b.x + h * 0.4f, a.y - h * 0.8f}, st.runwayMarking, text);
}

void drawNorthArrow(ImDrawList &dl, const Camera &cam, ImVec2 origin, ImVec2 size, const MapStyle &st)
{
    const float fs = ImGui::GetFontSize();
    const float needle = fs * 1.1f;        // half length of the needle
    const float radius = fs * 2.4f;        // disk; leaves room for the "N" beyond the north tip
    const float margin = fs * 0.5f;
    const ImVec2 c{origin.x + size.x - radius - margin, origin.y + radius + margin};

    // Screen direction of true north: up when north up, else turned by -headingUp
    const float a = static_cast<float>(-cam.headingUpDeg * std::numbers::pi / 180.0);
    const ImVec2 n{std::sin(a), -std::cos(a)}, side{-n.y, n.x};
    auto at = [&](float u, float v) { return ImVec2{c.x + n.x * u + side.x * v, c.y + n.y * u + side.y * v}; };
    const float w = needle * 0.3f;

    dl.AddCircleFilled(c, radius, st.labelBackground, 32);
    dl.AddCircle(c, radius, st.compassSouth, 32, 1.0f);
    // South half, then the two-tone north half on top
    dl.AddTriangleFilled(at(-needle, 0), at(0, w), at(0, -w), st.compassSouth);
    dl.AddTriangleFilled(at(needle, 0), at(0, -w), at(0, 0), st.compassNorth);
    dl.AddTriangleFilled(at(needle, 0), at(0, 0), at(0, w), st.compassNorthShade);

    const ImVec2 ts = ImGui::CalcTextSize("N");
    const ImVec2 lp = at(needle + fs * 0.6f, 0);
    dl.AddText({lp.x - ts.x * 0.5f, lp.y - ts.y * 0.5f}, st.compassNorth, "N");
}

} // namespace aptmap
