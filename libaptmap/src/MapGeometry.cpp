#include "aptmap/MapGeometry.h"

#include <mapbox/earcut.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <optional>
#include <unordered_map>

namespace aptmap {

using aptdat::Path;

SurfaceClass classifySurface(int code)
{
    switch (code) {
    case 3:  // turf / grass
    case 4:  // dirt
    case 5:  // gravel
    case 12: // dry lakebed
    case 14: // snow / ice
        return SurfaceClass::Soft;
    case 13:
        return SurfaceClass::Water;
    case 15:
        return SurfaceClass::Transparent;
    default:
        return SurfaceClass::Hard; // 1 asphalt, 2 concrete, 20-38 / 50-57 X-Plane 12 variants
    }
}

LineClass classifyLine(int t)
{
    switch (t) {
    // Wide variants (10-14, 60-64: "*_wide.lin") like their normal-width lines
    case 1:  case 51:            // taxiway centreline
    case 10: case 60:            //   wide
    case 7:  case 57:            // centreline in ILS critical area
    case 11: case 61:            //   wide
        return LineClass::Centreline;
    case 3:  case 53:            // taxiway edge (double solid)
    case 19:                     // wide yellow
        return LineClass::Edge;
    case 4:  case 54:            // runway hold position
    case 12: case 62:            //   wide
        return LineClass::RunwayHold;
    case 5:  case 55:            // other hold position
    case 13: case 63:            //   wide
    case 6:  case 56:            // ILS hold position
    case 14: case 64:            //   wide
        return LineClass::OtherHold;
    case 30: case 31: case 32: case 80: case 81: case 82: // red (solid, dashed, wide)
        return LineClass::Red;
    case 40: case 90:
        return LineClass::Orange;
    case 41: case 91:
        return LineClass::Blue;
    case 42: case 92:
        return LineClass::Green;
    default:
        if ((t >= 20 && t <= 27) || (t >= 70 && t <= 79)) {
            return LineClass::White; // roadway / white markings
        }
        return LineClass::Other;
    }
}

bool isTaxiLine(int t)
{
    return (t >= 1 && t <= 14) || t == 19 || (t >= 51 && t <= 64) || // yellow taxiway markings
           (t >= 30 && t <= 42) || (t >= 80 && t <= 92);             // red, orange, blue, green lines
}

bool isGuideLine(int t)
{
    switch (t) {
    case 1: case 7: case 10: case 51: case 57: case 60: // taxiway centrelines
    case 8: case 9: case 58: case 59:                   // parking lead-in lines
        return true;
    default:
        return false;
    }
}

float lineWidthMetres(int t)
{
    // Width of the painted texture span in X-Plane 12's line definitions,
    // Resources/default scenery/sim objects/apt_lines/<type>_*.lin:
    // (S_OFFSET right - left) / TEX_WIDTH * SCALE (horizontal). Rounded to cm.
    if (t >= 51 && t <= 92) {
        t -= 50; // black-bordered variant: same coloured line as the base type
    }
    switch (t) {
    case 1:  case 2:  case 8:    return 0.19f; // single taxi, dashed, parking
    case 3:  case 5:  case 9:    return 0.42f; // double taxi, single hold, double parking
    case 4:                      return 0.89f; // runway hold (double)
    case 6:                      return 0.75f; // ILS hold
    case 7:                      return 0.47f; // ILS critical centreline
    case 10:                     return 0.31f; // single taxi wide
    case 11:                     return 0.78f; // ILS critical centreline wide
    case 12:                     return 1.78f; // runway hold wide
    case 13:                     return 0.84f; // other hold wide
    case 14:                     return 1.50f; // ILS hold wide
    case 19:                     return 1.09f; // taxi hatch
    case 20: case 22: case 23:   return 0.19f; // roadway edge / dashed
    case 21:                     return 0.44f; // roadway edge zipper
    case 24: case 25:            return 0.31f; // roadway wide
    case 30: case 31:            return 0.19f; // red
    case 32:                     return 0.31f; // red wide
    case 40: case 41: case 42:   return 0.19f; // orange, blue, green
    default:                     return 0.3f;
    }
}

void Bounds::add(Vec2 p)
{
    min.x = std::min(min.x, p.x);
    min.y = std::min(min.y, p.y);
    max.x = std::max(max.x, p.x);
    max.y = std::max(max.y, p.y);
}

void Bounds::add(const Bounds &b)
{
    if (b.valid()) {
        add(b.min);
        add(b.max);
    }
}

std::vector<Vec2> convexHull(std::vector<Vec2> points)
{
    // Andrew's monotone chain
    std::sort(points.begin(), points.end(), [](Vec2 a, Vec2 b) { return a.x != b.x ? a.x < b.x : a.y < b.y; });
    points.erase(std::unique(points.begin(), points.end(), [](Vec2 a, Vec2 b) { return a.x == b.x && a.y == b.y; }),
                 points.end());
    if (points.size() < 3) {
        return points;
    }
    auto cross = [](Vec2 o, Vec2 a, Vec2 b) {
        return static_cast<double>(a.x - o.x) * (b.y - o.y) - static_cast<double>(a.y - o.y) * (b.x - o.x);
    };
    std::vector<Vec2> hull(points.size() * 2);
    std::size_t k = 0;
    for (const Vec2 p : points) { // lower hull
        while (k >= 2 && cross(hull[k - 2], hull[k - 1], p) <= 0) {
            --k;
        }
        hull[k++] = p;
    }
    for (std::size_t i = points.size() - 1, lower = k + 1; i-- > 0;) { // upper hull
        const Vec2 p = points[i];
        while (k >= lower && cross(hull[k - 2], hull[k - 1], p) <= 0) {
            --k;
        }
        hull[k++] = p;
    }
    hull.resize(k - 1); // last point repeats the first
    return hull;
}

std::vector<Vec2> simplifyPolyline(const std::vector<Vec2> &p, float tol)
{
    if (p.size() < 3) {
        return p;
    }
    std::vector<char> keep(p.size(), 0);
    keep.front() = keep.back() = 1;
    // Iterative Douglas-Peucker: ranges still to split
    std::vector<std::pair<std::size_t, std::size_t>> stack{{0, p.size() - 1}};
    while (!stack.empty()) {
        const auto [a, b] = stack.back();
        stack.pop_back();
        const Vec2 d = p[b] - p[a];
        const float len2 = d.x * d.x + d.y * d.y;
        float best = tol;
        std::size_t bi = 0;
        for (std::size_t k = a + 1; k < b; ++k) {
            // Distance to the chord as a segment, not as an infinite line: a point
            // whose perpendicular foot falls beyond an end (a line doubling back)
            // is measured to that end, so it is not dropped as "on the line".
            // Coinciding ends (closed rings): distance to point a.
            const Vec2 v = p[k] - p[a];
            const float t = len2 > 1e-12f ? std::clamp((v.x * d.x + v.y * d.y) / len2, 0.0f, 1.0f) : 0.0f;
            const float dist = length(v - d * t);
            if (dist > best) {
                best = dist;
                bi = k;
            }
        }
        if (bi != 0) {
            keep[bi] = 1;
            stack.emplace_back(a, bi);
            stack.emplace_back(bi, b);
        }
    }
    std::vector<Vec2> out;
    for (std::size_t k = 0; k < p.size(); ++k) {
        if (keep[k]) {
            out.push_back(p[k]);
        }
    }
    return out;
}

const std::vector<Vec2> &linePointsFor(const LineShape &line, double metresPerPixel)
{
    const double allowed = metresPerPixel * 0.5; // half a pixel
    for (std::size_t i = kLineLodToleranceM.size(); i-- > 0;) {
        if (kLineLodToleranceM[i] <= allowed && !line.simplified[i].empty()) {
            return line.simplified[i];
        }
    }
    return line.points;
}

namespace {

Bounds boundsOf(const std::vector<Vec2> &pts)
{
    Bounds b;
    for (Vec2 p : pts) {
        b.add(p);
    }
    return b;
}

constexpr double kDeg = std::numbers::pi / 180.0;

struct Builder {
    const aptdat::Airport &apt;
    const GeometryOptions &opt;
    MapGeometry            g;

    Vec2 local(const aptdat::LatLon &p) const { return g.projection.toLocal(p); }

    std::vector<Vec2> flatten(const Path &path, double segmentM = 0.0) const
    {
        std::vector<Vec2> out;
        for (const auto &p : aptdat::tessellate(path, segmentM > 0.0 ? segmentM : opt.curveSegmentM)) {
            out.push_back(local(p));
        }
        return out;
    }

    // Triangulates rings (outer first, then holes) flattened at segmentM.
    // Returns an empty mesh if the outer ring is unusable.
    Mesh triangulate(const std::vector<Path> &rings, double segmentM, std::vector<std::vector<Vec2>> *outlines)
    {
        Mesh mesh;
        std::vector<std::vector<std::array<double, 2>>> polygon;
        for (std::size_t r = 0; r < rings.size(); ++r) {
            Path ring = rings[r];
            ring.closed = true; // unterminated rings are still filled
            auto pts = flatten(ring, segmentM);
            if (pts.size() < 3) {
                if (r == 0) {
                    return {}; // no usable outer ring
                }
                continue;
            }
            auto &poly = polygon.emplace_back();
            for (Vec2 p : pts) {
                poly.push_back({p.x, p.y});
                mesh.vertices.push_back(p);
            }
            if (outlines) {
                outlines->push_back(std::move(pts));
            }
        }
        if (!polygon.empty()) {
            mesh.indices = mapbox::earcut<std::uint32_t>(polygon);
        }
        return mesh;
    }

    // Painted lines along a path, split wherever the line type changes.
    void addPathLines(const Path &path)
    {
        const std::size_t n = path.nodes.size();
        if (n < 2) {
            return;
        }
        const std::size_t segments = path.closed ? n : n - 1;
        LineShape cur;
        bool open = false;
        auto flush = [&] {
            if (open && cur.points.size() >= 2) {
                cur.bounds = boundsOf(cur.points);
                for (std::size_t i = 0; i < kLineLodToleranceM.size(); ++i) {
                    cur.simplified[i] = simplifyPolyline(cur.points, kLineLodToleranceM[i]); // from the full line: errors do not add up
                }
                g.lines.push_back(std::move(cur));
            }
            cur = {};
            open = false;
        };
        // Edge lights (separate attribute on the same nodes)
        LightShape light;
        bool lightOpen = false;
        auto flushLight = [&] {
            if (lightOpen && light.points.size() >= 2) {
                light.bounds = boundsOf(light.points);
                g.edgeLights.push_back(std::move(light));
            }
            light = {};
            lightOpen = false;
        };

        for (std::size_t i = 0; i < segments; ++i) {
            const auto &a = path.nodes[i];
            const auto &b = path.nodes[(i + 1) % n];
            const std::optional<EdgeLight> edge = a.lightType == 102   ? std::optional(EdgeLight::Blue)
                                                  : a.lightType == 106 ? std::optional(EdgeLight::Red)
                                                                       : std::nullopt;
            if (a.lineType == 0 && !edge) {
                flush();
                flushLight();
                continue;
            }
            const auto pts = flatten(Path{{a, b}, false});
            if (!edge) {
                flushLight();
            } else if (lightOpen && light.colour == *edge) {
                light.points.insert(light.points.end(), pts.begin() + 1, pts.end());
            } else {
                flushLight();
                light.colour = *edge;
                light.points = pts;
                lightOpen = true;
            }
            if (a.lineType == 0) {
                flush();
                continue;
            }
            const LineClass cls = classifyLine(a.lineType);
            const float widthM = lineWidthMetres(a.lineType);
            const bool guide = isGuideLine(a.lineType);
            const bool taxi = isTaxiLine(a.lineType);
            if (open && cur.cls == cls && cur.widthM == widthM && cur.guide == guide && cur.taxi == taxi) {
                cur.points.insert(cur.points.end(), pts.begin() + 1, pts.end());
            } else {
                flush();
                cur.cls = cls;
                cur.widthM = widthM;
                cur.guide = guide;
                cur.taxi = taxi;
                cur.points = pts;
                open = true;
            }
        }
        flush();
        flushLight();
    }

    void addPavement(const aptdat::Pavement &pav)
    {
        AreaShape area;
        area.surface = classifySurface(pav.surface);
        area.mesh = triangulate(pav.rings, opt.curveSegmentM, &area.outlines);
        if (area.mesh.vertices.empty()) {
            return;
        }
        area.coarseMesh = triangulate(pav.rings, opt.coarseCurveSegmentM, nullptr);
        area.bounds = boundsOf(area.mesh.vertices);
        g.bounds.add(area.bounds);
        g.pavements.push_back(std::move(area));

        for (const auto &ring : pav.rings) {
            addPathLines(ring);
        }
    }

    void addRunway(const aptdat::Runway &rwy)
    {
        RunwayShape s;
        s.ends = {local(rwy.ends[0].threshold), local(rwy.ends[1].threshold)};
        s.names = {rwy.ends[0].name, rwy.ends[1].name};
        s.widthM = static_cast<float>(rwy.widthM);
        s.surface = rwy.type == aptdat::RunwayType::Water ? SurfaceClass::Water : classifySurface(rwy.surface);

        const Vec2 d = s.ends[1] - s.ends[0];
        s.lengthM = length(d);
        const Vec2 dir = s.lengthM > 0 ? d * (1.0f / s.lengthM) : Vec2{0, 1};
        const Vec2 p = Vec2{-dir.y, dir.x} * (s.widthM * 0.5f);
        s.corners = {s.ends[0] + p, s.ends[1] + p, s.ends[1] - p, s.ends[0] - p};
        for (Vec2 c : s.corners) {
            g.bounds.add(c);
        }
        for (std::size_t i = 0; i < 2; ++i) {
            s.blastPadM[i] = static_cast<float>(std::max(0.0, rwy.ends[i].overrunM));
            s.displacedM[i] = std::clamp(static_cast<float>(rwy.ends[i].displacedM), 0.0f, s.lengthM * 0.45f);
            const Vec2 out = dir * (i == 0 ? -s.blastPadM[i] : s.blastPadM[i]);
            const Vec2 e = s.ends[i];
            s.blastPads[i] = {e + p, e + out + p, e + out - p, e - p};
            for (Vec2 c : s.blastPads[i]) {
                g.bounds.add(c);
            }
        }
        // Shoulders: apt.dat 1200 "surface code + 100 x width of each shoulder in
        // whole metres"; only a surface code: X-Plane 11's width, "some 3-5 meters"
        if (rwy.shoulder > 0 && s.surface == SurfaceClass::Hard) {
            s.shoulderM = rwy.shoulder >= 100 ? static_cast<float>(rwy.shoulder / 100)
                                              : std::clamp(s.widthM * 0.1f, 3.0f, 5.0f);
            const Vec2 a = s.outerEnd(0), b = s.outerEnd(1);
            const Vec2 qn = Vec2{-dir.y, dir.x};
            const Vec2 in = qn * (s.widthM * 0.5f), out = qn * (s.widthM * 0.5f + s.shoulderM);
            s.shoulders[0] = {a + in, b + in, b + out, a + out};
            s.shoulders[1] = {a - in, b - in, b - out, a - out};
            for (const auto &sh : s.shoulders) {
                for (Vec2 c : sh) {
                    g.bounds.add(c);
                }
            }
        }
        g.runways.push_back(std::move(s));
    }

    void addHelipad(const aptdat::Helipad &h)
    {
        HelipadShape s;
        s.centre = local(h.centre);
        s.name = h.name;
        const double hd = h.headingDeg * kDeg;
        const Vec2 along = Vec2{static_cast<float>(std::sin(hd)), static_cast<float>(std::cos(hd))} *
                           static_cast<float>(h.lengthM * 0.5);
        const Vec2 across = Vec2{static_cast<float>(std::cos(hd)), static_cast<float>(-std::sin(hd))} *
                            static_cast<float>(h.widthM * 0.5);
        s.corners = {s.centre + along - across, s.centre + along + across, s.centre - along + across,
                     s.centre - along - across};
        for (Vec2 c : s.corners) {
            g.bounds.add(c);
        }
        g.helipads.push_back(std::move(s));
    }

    void addTaxiNetwork()
    {
        std::unordered_map<int, Vec2> nodes;
        for (const auto &n : apt.taxiNodes) {
            nodes.emplace(n.id, local(n.pos));
        }

        std::vector<std::pair<int, int>> ends; // taxi node ids of each g.taxiEdges entry
        for (const auto &e : apt.taxiEdges) {
            auto a = nodes.find(e.from), b = nodes.find(e.to);
            if (a == nodes.end() || b == nodes.end()) {
                continue;
            }
            TaxiEdgeShape s{a->second, b->second, e.isRunway, !e.activeZones.empty(), e.name, e.widthClass, e.oneWay};
            g.bounds.add(s.a);
            g.bounds.add(s.b);
            g.taxiEdges.push_back(std::move(s));
            ends.emplace_back(e.from, e.to);
        }
        addTaxiwayLabels(ends);
    }

    // Label candidates: one per stretch of a named taxiway - the edges between
    // two junctions (a node where another taxiway or a runway meets it, or
    // where it branches or ends) - at the middle of the stretch. Per name the
    // longest stretches rank first; Label::spacingM thins them out by scale.
    // (Labelling single edges instead left e.g. a short stretch between two
    // parallel taxiways without a name when a longer edge of the same
    // taxiway was near.)
    static constexpr float kMinLabelledStretchM = 10.0f;
    void addTaxiwayLabels(const std::vector<std::pair<int, int>> &ends)
    {
        // Names meeting at each node; edges of each name at each node
        std::unordered_map<int, std::vector<const std::string *>> namesAt;
        std::unordered_map<std::string, std::unordered_map<int, std::vector<std::size_t>>> edgesAt;
        for (std::size_t i = 0; i < g.taxiEdges.size(); ++i) {
            const auto &e = g.taxiEdges[i];
            const std::string *key = e.isRunway ? nullptr : &e.name; // runways all alike: any one meets
            for (const int n : {ends[i].first, ends[i].second}) {
                auto &v = namesAt[n];
                const bool known = std::any_of(v.begin(), v.end(), [&](const std::string *x) {
                    return x == key || (x && key && *x == *key);
                });
                if (!known && (e.isRunway || !e.name.empty())) {
                    v.push_back(key);
                }
                if (!e.isRunway && !e.name.empty()) {
                    edgesAt[e.name][n].push_back(i);
                }
            }
        }

        struct Stretch {
            std::string name;
            Vec2        mid;
            float       len;
            std::size_t first; // lowest edge index: deterministic order
        };
        std::vector<Stretch> stretches;
        std::vector<char> done(g.taxiEdges.size(), 0);
        for (std::size_t i = 0; i < g.taxiEdges.size(); ++i) {
            const auto &e0 = g.taxiEdges[i];
            if (done[i] || e0.isRunway || e0.name.empty()) {
                continue;
            }
            const auto &at = edgesAt[e0.name];
            auto junction = [&](int n) { return namesAt[n].size() > 1 || at.at(n).size() != 2; };
            // Walk from edge i both ways to the junctions
            std::vector<std::size_t> chain{i};
            done[i] = 1;
            std::vector<Vec2> pts{e0.a, e0.b};
            for (int dir = 0; dir < 2; ++dir) {
                int node = dir == 0 ? ends[i].second : ends[i].first;
                std::size_t from = i;
                while (!junction(node)) {
                    const auto &two = at.at(node);
                    const std::size_t next = two[0] == from ? two[1] : two[0];
                    if (done[next]) {
                        break; // closed loop
                    }
                    done[next] = 1;
                    chain.push_back(next);
                    const auto &ne = g.taxiEdges[next];
                    const bool forward = ends[next].first == node;
                    const Vec2 p = forward ? ne.b : ne.a;
                    if (dir == 0) {
                        pts.push_back(p);
                    } else {
                        pts.insert(pts.begin(), p);
                    }
                    node = forward ? ends[next].second : ends[next].first;
                    from = next;
                }
            }
            float total = 0.0f;
            for (std::size_t k = 1; k < pts.size(); ++k) {
                total += length(pts[k] - pts[k - 1]);
            }
            Vec2 mid = pts.front();
            float half = total * 0.5f;
            for (std::size_t k = 1; k < pts.size(); ++k) {
                const float l = length(pts[k] - pts[k - 1]);
                if (half <= l) {
                    mid = l > 0.0f ? pts[k - 1] + (pts[k] - pts[k - 1]) * (half / l) : pts[k];
                    break;
                }
                half -= l;
            }
            stretches.push_back({e0.name, mid, total, *std::min_element(chain.begin(), chain.end())});
        }
        std::sort(stretches.begin(), stretches.end(), [](const Stretch &x, const Stretch &y) {
            if (x.name != y.name) {
                return x.name < y.name;
            }
            return x.len != y.len ? x.len > y.len : x.first < y.first;
        });

        // All stretches get a label; its spacing (to the labels ranking before
        // it) decides from which scale on it is shown
        std::size_t groupStart = 0;
        for (std::size_t i = 0; i < stretches.size(); ++i) {
            const Stretch &st = stretches[i];
            if (i > 0 && st.name != stretches[i - 1].name) {
                groupStart = g.taxiwayLabels.size();
            }
            if (st.len < kMinLabelledStretchM) {
                continue; // a piece inside a junction
            }
            Label l{st.mid, st.name};
            for (std::size_t k = groupStart; k < g.taxiwayLabels.size(); ++k) {
                l.spacingM = std::min(l.spacingM, length(g.taxiwayLabels[k].pos - st.mid));
            }
            g.taxiwayLabels.push_back(std::move(l));
        }
    }

    void build()
    {
        Bounds boundaryBounds; // added last: contentBounds leaves the boundary out
        for (const auto &b : apt.boundaries) {
            for (Path ring : b.rings) {
                ring.closed = true;
                auto pts = flatten(ring);
                if (pts.size() >= 3) {
                    pts.push_back(pts.front());
                    Polyline line{std::move(pts), {}};
                    line.bounds = boundsOf(line.points);
                    boundaryBounds.add(line.bounds);
                    g.boundaries.push_back(std::move(line));
                }
            }
        }
        for (const auto &p : apt.pavements) {
            addPavement(p);
        }
        for (const auto &l : apt.linearFeatures) {
            for (const auto &path : l.paths) {
                addPathLines(path);
            }
        }
        for (const auto &r : apt.runways) {
            addRunway(r);
        }
        for (const auto &h : apt.helipads) {
            addHelipad(h);
        }
        addTaxiNetwork();
        for (const auto &s : apt.startupLocations) {
            StartupShape shape{local(s.pos), static_cast<float>(s.headingDeg), s.type, s.name, s.widthClass,
                               parkingUse(s.operationType)};
            g.bounds.add(shape.pos);
            g.startups.push_back(std::move(shape));
        }
        for (const auto &l : g.lines) {
            g.bounds.add(l.bounds);
        }
        for (const auto &l : g.edgeLights) {
            g.bounds.add(l.bounds); // light strings may have no paint
        }
        g.contentBounds = g.bounds;
        if (boundaryBounds.valid()) {
            g.bounds.add(boundaryBounds);
        }
        if (!g.bounds.valid()) {
            g.bounds.add(Vec2{-500, -500});
            g.bounds.add(Vec2{500, 500});
        }
        if (!g.contentBounds.valid()) {
            g.contentBounds = g.bounds; // boundary only (or nothing)
        }
        buildOutlines();
    }

    // Convex hulls of what the bounds cover (content, then with the boundary)
    void buildOutlines()
    {
        std::vector<Vec2> pts;
        for (const auto &a : g.pavements) {
            pts.insert(pts.end(), a.mesh.vertices.begin(), a.mesh.vertices.end());
        }
        for (const auto &r : g.runways) {
            pts.insert(pts.end(), r.corners.begin(), r.corners.end());
            for (const auto &pad : r.blastPads) {
                pts.insert(pts.end(), pad.begin(), pad.end());
            }
            if (r.shoulderM > 0.0f) {
                for (const auto &sh : r.shoulders) {
                    pts.insert(pts.end(), sh.begin(), sh.end());
                }
            }
        }
        for (const auto &h : g.helipads) {
            pts.insert(pts.end(), h.corners.begin(), h.corners.end());
        }
        for (const auto &e : g.taxiEdges) {
            pts.push_back(e.a);
            pts.push_back(e.b);
        }
        for (const auto &s : g.startups) {
            pts.push_back(s.pos);
        }
        for (const auto &l : g.lines) {
            pts.insert(pts.end(), l.points.begin(), l.points.end());
        }
        for (const auto &l : g.edgeLights) {
            pts.insert(pts.end(), l.points.begin(), l.points.end());
        }
        auto corners = [](const Bounds &b) {
            return std::vector<Vec2>{b.min, {b.max.x, b.min.y}, b.max, {b.min.x, b.max.y}};
        };
        g.contentOutline = convexHull(pts);
        for (const auto &b : g.boundaries) {
            pts.insert(pts.end(), b.points.begin(), b.points.end());
        }
        g.outline = convexHull(std::move(pts));
        if (g.outline.size() < 3) {
            g.outline = corners(g.bounds);
        }
        if (g.contentOutline.size() < 3) {
            g.contentOutline = g.outline;
        }
    }
};

aptdat::LatLon chooseOrigin(const aptdat::Airport &apt)
{
    if (apt.hasReference) {
        return apt.reference;
    }
    if (!apt.taxiNodes.empty()) {
        return apt.taxiNodes.front().pos;
    }
    if (!apt.startupLocations.empty()) {
        return apt.startupLocations.front().pos;
    }
    for (const auto &p : apt.pavements) {
        if (!p.rings.empty() && !p.rings.front().nodes.empty()) {
            return p.rings.front().nodes.front().pos;
        }
    }
    return {};
}

} // namespace

ParkingUse parkingUse(std::string_view operationType)
{
    if (operationType == "general_aviation") {
        return ParkingUse::GeneralAviation;
    }
    if (operationType == "airline") {
        return ParkingUse::Airline;
    }
    if (operationType == "cargo") {
        return ParkingUse::Cargo;
    }
    if (operationType == "military") {
        return ParkingUse::Military;
    }
    return ParkingUse::Unknown;
}

MapGeometry buildMapGeometry(const aptdat::Airport &airport, const GeometryOptions &options)
{
    Builder b{airport, options, {}};
    b.g.projection = LocalProjection(chooseOrigin(airport));
    b.build();
    return std::move(b.g);
}

} // namespace aptmap
