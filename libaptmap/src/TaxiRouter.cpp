#include "aptmap/TaxiRouter.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numeric>
#include <optional>
#include <numbers>
#include <queue>
#include <unordered_map>
#include <unordered_set>

namespace aptmap {

namespace {

struct Edge {
    int    to;
    double length;
    double cost;
    int    name;   // index into Graph::names, -1 = none
    char   width;  // ICAO class 'A'..'F' of the taxiway, 0 = not restricted
    bool   line;   // not part of a network taxiway: guide line, join or start / end connection
};

// Segment of the graph as drawn (for attaching the start / end point)
struct Segment {
    int    a, b;
    bool   oneWay; // only a -> b
    double factor; // cost per metre
    int    name;
    char   width;
    bool   line = false; // from the guide lines (merged into a network graph)
};

struct Graph {
    std::vector<Vec2>              nodes;
    std::vector<std::vector<Edge>> adj;
    std::vector<Segment>           segments;
    std::vector<std::string>       names;
    // Points added on a segment (parameter t, node); connected in order along
    // the segment by linkSplits()
    std::vector<std::vector<std::pair<double, int>>> splits;

    int addNode(Vec2 p)
    {
        nodes.push_back(p);
        adj.emplace_back();
        return static_cast<int>(nodes.size()) - 1;
    }
    void link(int a, int b, double factor, int name, char width = 0, bool line = false)
    {
        const double len = length(nodes[static_cast<std::size_t>(b)] - nodes[static_cast<std::size_t>(a)]);
        adj[static_cast<std::size_t>(a)].push_back({b, len, len * factor, name, width, line});
    }
    void addSegment(int a, int b, bool oneWay, double factor, int name, char width = 0, bool line = false)
    {
        if (a == b) {
            return;
        }
        link(a, b, factor, name, width, line);
        if (!oneWay) {
            link(b, a, factor, name, width, line);
        }
        segments.push_back({a, b, oneWay, factor, name, width, line});
    }
    int nameIndex(const std::string &n)
    {
        if (n.empty()) {
            return -1;
        }
        const auto it = std::find(names.begin(), names.end(), n);
        if (it != names.end()) {
            return static_cast<int>(it - names.begin());
        }
        names.push_back(n);
        return static_cast<int>(names.size()) - 1;
    }
};

// Closest point on segment ab to p: parameter t in [0, 1] and distance
double project(Vec2 p, Vec2 a, Vec2 b, double &t)
{
    const Vec2 ab = b - a;
    const double len2 = static_cast<double>(ab.x) * ab.x + static_cast<double>(ab.y) * ab.y;
    t = len2 > 0.0 ? std::clamp(((p.x - a.x) * static_cast<double>(ab.x) + (p.y - a.y) * static_cast<double>(ab.y)) / len2,
                                0.0, 1.0)
                   : 0.0;
    const Vec2 q{static_cast<float>(a.x + ab.x * t), static_cast<float>(a.y + ab.y * t)};
    return length(p - q);
}

Graph networkGraph(const aptdat::Airport &apt, const MapGeometry &g, const RouteOptions &opt)
{
    Graph graph;
    std::unordered_map<int, int> index;
    for (const auto &n : apt.taxiNodes) {
        index.emplace(n.id, graph.addNode(g.projection.toLocal(n.pos)));
    }
    for (const auto &e : apt.taxiEdges) {
        const auto a = index.find(e.from), b = index.find(e.to);
        if (a == index.end() || b == index.end()) {
            continue;
        }
        const char width = !e.isRunway && e.widthClass >= 'A' && e.widthClass <= 'F' ? e.widthClass : 0;
        graph.addSegment(a->second, b->second, e.oneWay, e.isRunway ? opt.runwayCostFactor : 1.0,
                         graph.nameIndex(e.name), width);
    }
    return graph;
}

// A plain yellow marking that is not a guide line (apt.dat types 2 / 52,
// "miscellaneous boundary", single solid yellow - looks like a centreline)
// running through one of `standPoints` (within standLineM): some sceneries
// paint the line to a parking position that way (EDDM 801C).
bool isStandLine(const LineShape &l, const std::vector<Vec2> &standPoints, const RouteOptions &opt)
{
    if (l.guide || !l.taxi || l.cls != LineClass::Other || standPoints.empty()) {
        return false;
    }
    for (const Vec2 p : standPoints) {
        const auto r = static_cast<float>(opt.standLineM);
        if (p.x < l.bounds.min.x - r || p.x > l.bounds.max.x + r || p.y < l.bounds.min.y - r || p.y > l.bounds.max.y + r) {
            continue;
        }
        for (std::size_t k = 1; k < l.points.size(); ++k) {
            double t;
            if (project(p, l.points[k - 1], l.points[k], t) <= opt.standLineM) {
                return true;
            }
        }
    }
    return false;
}

// Guide lines as a graph: polyline vertices, an end close to another line
// joins it (T-junctions), points closer than lineMergeM are merged. Plain
// yellow lines through `standPoints` (start / destination stand) count as
// guide lines too (isStandLine).
Graph linesGraph(const MapGeometry &g, const RouteOptions &opt, const std::vector<Bounds> &areas,
                 const std::vector<Vec2> &standPoints)
{
    std::vector<const std::vector<Vec2> *> polys;
    std::vector<Bounds> polyBounds;
    for (const auto &l : g.lines) {
        const bool inArea = areas.empty() || std::any_of(areas.begin(), areas.end(),
                                                         [&](const Bounds &b) { return b.intersects(l.bounds); });
        if ((l.guide || isStandLine(l, standPoints, opt)) && l.points.size() >= 2 && inArea) {
            polys.push_back(&l.points);
            polyBounds.push_back(l.bounds);
        }
    }
    std::vector<Vec2> raw;                  // raw nodes
    std::vector<std::pair<int, int>> links; // raw edges
    std::vector<std::vector<int>> vertexNode(polys.size());
    for (std::size_t i = 0; i < polys.size(); ++i) {
        for (const Vec2 p : *polys[i]) {
            vertexNode[i].push_back(static_cast<int>(raw.size()));
            raw.push_back(p);
        }
    }

    // Ends near another line: split that segment there and link the end to it
    struct Split {
        double t;
        int    node;
    };
    std::vector<std::vector<std::vector<Split>>> splits(polys.size());
    for (std::size_t i = 0; i < polys.size(); ++i) {
        splits[i].resize(polys[i]->size() - 1);
    }
    struct Snap {
        bool        found = false;
        std::size_t j = 0, k = 0;
        double      t = 0.0, d = 0.0;
    };
    for (std::size_t i = 0; i < polys.size(); ++i) {
        const auto &pi = *polys[i];
        Snap snaps[2];
        for (int e = 0; e < 2; ++e) {
            const std::size_t end = e == 0 ? 0 : pi.size() - 1;
            const Vec2 p = pi[end];
            const Vec2 inner = pi[e == 0 ? 1 : pi.size() - 2]; // the end's segment: p - inner
            double best = opt.lineSnapM;
            Snap &sn = snaps[e];
            for (std::size_t j = 0; j < polys.size(); ++j) {
                const Bounds &b = polyBounds[j];
                if (p.x < b.min.x - best || p.x > b.max.x + best || p.y < b.min.y - best || p.y > b.max.y + best) {
                    continue;
                }
                const auto &pj = *polys[j];
                for (std::size_t k = 0; k + 1 < pj.size(); ++k) {
                    if (j == i && (k + 1 == end || k == end || (end == 0 && k == 0))) {
                        continue; // the end's own segment(s)
                    }
                    double t, u;
                    if (project(pj[k], p, inner, u) < opt.lineMergeM &&
                        project(pj[k + 1], p, inner, u) < opt.lineMergeM) {
                        continue; // lies along the end's own segment (the line drawn twice)
                    }
                    const double d = project(p, pj[k], pj[k + 1], t);
                    if (d < best) {
                        best = d;
                        sn = {true, j, k, t, d};
                    }
                }
            }
        }
        // Both ends onto the same other line, running along it (a short dash
        // of a dashed lead-in next to the previous dash): only the closer end
        // joins it, the other stays a dead end and leads on (to the next dash
        // or the taxiway). A bar across a line keeps both.
        if (snaps[0].found && snaps[1].found && snaps[0].j == snaps[1].j && snaps[0].j != i) {
            const Snap &near = snaps[snaps[0].d <= snaps[1].d ? 0 : 1];
            const auto &pj = *polys[near.j];
            const Vec2 own = pi.back() - pi.front(), other = pj[near.k + 1] - pj[near.k];
            const float lo = length(own), lt = length(other);
            if (lo > 1e-3f && lt > 1e-3f && std::abs((own.x * other.x + own.y * other.y) / (lo * lt)) > 0.9f) {
                snaps[&near == &snaps[0] ? 1 : 0].found = false;
            }
        }
        for (int e = 0; e < 2; ++e) {
            const Snap &sn = snaps[e];
            if (!sn.found) {
                continue;
            }
            const std::size_t end = e == 0 ? 0 : pi.size() - 1;
            const auto &pj = *polys[sn.j];
            const Vec2 q = pj[sn.k] + (pj[sn.k + 1] - pj[sn.k]) * static_cast<float>(sn.t);
            const int node = static_cast<int>(raw.size());
            raw.push_back(q);
            splits[sn.j][sn.k].push_back({sn.t, node});
            links.emplace_back(vertexNode[i][end], node);
        }
    }
    for (std::size_t i = 0; i < polys.size(); ++i) {
        for (std::size_t k = 0; k + 1 < polys[i]->size(); ++k) {
            auto &sp = splits[i][k];
            std::sort(sp.begin(), sp.end(), [](const Split &x, const Split &y) { return x.t < y.t; });
            int prev = vertexNode[i][k];
            for (const auto &s : sp) {
                links.emplace_back(prev, s.node);
                prev = s.node;
            }
            links.emplace_back(prev, vertexNode[i][k + 1]);
        }
    }

    // Merge close points (grid of lineMergeM cells, union-find)
    std::vector<int> parent(raw.size());
    std::iota(parent.begin(), parent.end(), 0);
    auto find = [&](int x) {
        while (parent[static_cast<std::size_t>(x)] != x) {
            parent[static_cast<std::size_t>(x)] = parent[static_cast<std::size_t>(parent[static_cast<std::size_t>(x)])];
            x = parent[static_cast<std::size_t>(x)];
        }
        return x;
    };
    const double cell = opt.lineMergeM;
    auto key = [](long long cx, long long cy) { return (cx << 32) ^ (cy & 0xffffffffLL); };
    std::unordered_map<long long, std::vector<int>> grid;
    for (std::size_t n = 0; n < raw.size(); ++n) {
        const auto cx = static_cast<long long>(std::floor(raw[n].x / cell));
        const auto cy = static_cast<long long>(std::floor(raw[n].y / cell));
        for (long long dx = -1; dx <= 1; ++dx) {
            for (long long dy = -1; dy <= 1; ++dy) {
                const auto it = grid.find(key(cx + dx, cy + dy));
                if (it == grid.end()) {
                    continue;
                }
                for (const int m : it->second) {
                    if (length(raw[n] - raw[static_cast<std::size_t>(m)]) <= cell) {
                        parent[static_cast<std::size_t>(find(static_cast<int>(n)))] = find(m);
                    }
                }
            }
        }
        grid[key(cx, cy)].push_back(static_cast<int>(n));
    }

    Graph graph;
    std::vector<int> nodeOf(raw.size(), -1);
    for (std::size_t n = 0; n < raw.size(); ++n) {
        const auto r = static_cast<std::size_t>(find(static_cast<int>(n)));
        if (nodeOf[r] < 0) {
            nodeOf[r] = graph.addNode(raw[r]);
        }
        nodeOf[n] = nodeOf[r];
    }
    for (const auto &[a, b] : links) {
        graph.addSegment(nodeOf[static_cast<std::size_t>(a)], nodeOf[static_cast<std::size_t>(b)], false, 1.0, -1);
    }
    return graph;
}

// Node on segment `segIndex` at parameter t: its end node within 0.5 m (a
// junction), else a new node splitting it (linked like the segment).
int splitAt(Graph &graph, int segIndex, double t)
{
    const Segment seg = graph.segments[static_cast<std::size_t>(segIndex)]; // copy: addNode may reallocate
    const Vec2 a = graph.nodes[static_cast<std::size_t>(seg.a)], b = graph.nodes[static_cast<std::size_t>(seg.b)];
    const double segLen = length(b - a);
    if (t * segLen < 0.5) {
        return seg.a;
    }
    if ((1.0 - t) * segLen < 0.5) {
        return seg.b;
    }
    const int on = graph.addNode(a + (b - a) * static_cast<float>(t));
    if (graph.splits.size() < graph.segments.size()) {
        graph.splits.resize(graph.segments.size());
    }
    graph.splits[static_cast<std::size_t>(segIndex)].emplace_back(t, on);
    return on;
}

// Connects the points split into each segment in order along it (end, split
// points by t, end; backwards too unless one-way). Linking each split point
// only to the segment's ends would force detours over an end when a segment
// carries several (e.g. a long row line joined by a lane and the stand).
void linkSplits(Graph &graph)
{
    for (std::size_t k = 0; k < graph.splits.size(); ++k) {
        auto &sp = graph.splits[k];
        if (sp.empty()) {
            continue;
        }
        std::sort(sp.begin(), sp.end());
        const Segment seg = graph.segments[k];
        int prev = seg.a;
        auto chain = [&](int next) {
            graph.link(prev, next, seg.factor, seg.name, seg.width, seg.line);
            if (!seg.oneWay) {
                graph.link(next, prev, seg.factor, seg.name, seg.width, seg.line);
            }
            prev = next;
        };
        for (const auto &[t, node] : sp) {
            chain(node);
        }
        chain(seg.b);
        sp.clear();
    }
}

// Adds the guide lines graph `lines` to the network graph `net` (two-way,
// lineCostFactor) and joins every line node within lineJoinM of a network
// edge to that edge; dead ends from up to lineEndJoinM, unless that hop passes
// a parking position in `stands`.
void mergeLines(Graph &net, const Graph &lines, const RouteOptions &opt, const std::vector<StartupShape> &stands)
{
    const auto netSegments = net.segments.size();
    const int offset = static_cast<int>(net.nodes.size());
    for (const Vec2 p : lines.nodes) {
        net.addNode(p);
    }
    // Line segments running along a network edge belong to its taxiway: they
    // take its name (so a manual route treats the painted line like the
    // taxiway) and, if it is one-way, its direction (the painted line beside
    // an exit lane must not be driven backwards); along a runway edge (costing
    // more per metre) only its cost - the short pieces of crossing and turn-on
    // lines parallel to it are no taxiing along the runway. The nearest such
    // edge counts. Not its size class: the lines stay unchecked (a lead-in to
    // a stand for small aircraft).
    for (const Segment &s : lines.segments) {
        int a = s.a + offset, b = s.b + offset;
        const Vec2 pa = lines.nodes[static_cast<std::size_t>(s.a)], pb = lines.nodes[static_cast<std::size_t>(s.b)];
        const Vec2 d = pb - pa, mid = (pa + pb) * 0.5f;
        const float len = length(d);
        const Segment *along = nullptr;
        bool reversed = false;
        double best = opt.lineAlongM;
        for (std::size_t k = 0; k < netSegments && len >= 1e-3f; ++k) {
            const Segment &e = net.segments[k];
            const Vec2 ea = net.nodes[static_cast<std::size_t>(e.a)], eb = net.nodes[static_cast<std::size_t>(e.b)];
            const Vec2 ed = eb - ea;
            const float elen = length(ed);
            double t;
            const double dist = elen < 1e-3f ? best : project(mid, ea, eb, t);
            if (dist >= best) {
                continue;
            }
            const float cosAngle = (d.x * ed.x + d.y * ed.y) / (len * elen);
            if (std::abs(cosAngle) < 0.9f) {
                continue; // crossing, not running along
            }
            best = dist;
            along = &e;
            reversed = cosAngle < 0.0f;
        }
        if (!along) {
            net.addSegment(a, b, false, opt.lineCostFactor, -1, 0, true);
            continue;
        }
        if (along->oneWay && reversed) {
            std::swap(a, b); // the line was drawn against the edge's direction
        }
        const Segment e = *along; // addSegment may reallocate net.segments
        const bool runway = e.factor > 1.0;
        net.addSegment(a, b, e.oneWay, std::max(opt.lineCostFactor, e.factor), runway ? -1 : e.name, 0, true);
    }
    // Line points near a network edge; dead ends also from farther away (a
    // lead-in ending short of the taxiway), unless the hop passes within
    // otherStandRadiusM of a parking position (running past a stand, e.g. from
    // the outer end of a bar across its lead-in). Degree = distinct
    // neighbours: a line drawn twice in the data still ends there.
    std::vector<std::vector<int>> neighbours(lines.nodes.size());
    for (const Segment &s : lines.segments) {
        neighbours[static_cast<std::size_t>(s.a)].push_back(s.b);
        neighbours[static_cast<std::size_t>(s.b)].push_back(s.a);
    }
    for (auto &nb : neighbours) {
        std::sort(nb.begin(), nb.end());
        nb.erase(std::unique(nb.begin(), nb.end()), nb.end());
    }
    auto passesStand = [&](Vec2 p, Vec2 q) {
        Bounds hop;
        hop.add(p);
        hop.add(q);
        const auto r = static_cast<float>(opt.otherStandRadiusM);
        for (const auto &st : stands) {
            if (st.pos.x < hop.min.x - r || st.pos.x > hop.max.x + r || st.pos.y < hop.min.y - r ||
                st.pos.y > hop.max.y + r || length(st.pos - p) < opt.lineJoinM) {
                continue; // far off, or the line ends at it
            }
            double t;
            if (project(st.pos, p, q, t) < opt.otherStandRadiusM) {
                return true;
            }
        }
        return false;
    };
    for (std::size_t i = 0; i < lines.nodes.size(); ++i) {
        const Vec2 p = lines.nodes[i];
        double best = neighbours[i].size() <= 1 ? opt.lineEndJoinM : opt.lineJoinM;
        int bestSeg = -1;
        double bestT = 0.0;
        for (std::size_t k = 0; k < netSegments; ++k) {
            const Segment &seg = net.segments[k];
            const Vec2 sa = net.nodes[static_cast<std::size_t>(seg.a)], sb = net.nodes[static_cast<std::size_t>(seg.b)];
            double t;
            const double d = project(p, sa, sb, t);
            if (d >= best || (d > opt.lineJoinM && passesStand(p, sa + (sb - sa) * static_cast<float>(t)))) {
                continue;
            }
            best = d;
            bestSeg = static_cast<int>(k);
            bestT = t;
        }
        if (bestSeg < 0) {
            continue;
        }
        const int on = splitAt(net, bestSeg, bestT);
        const int node = offset + static_cast<int>(i);
        // A longer hop (a lead-in ending short of the taxiway) costs like a start / end connection
        const double factor = best > opt.lineJoinM ? opt.attachCostFactor : 1.0;
        net.link(node, on, factor, -1, 0, true);
        net.link(on, node, factor, -1, 0, true);
    }

    // Network dead ends (a lane stopping short of a painted row line) join the
    // nearest guide line, like the lines' dead ends join the network
    const std::size_t lineSegmentsEnd = net.segments.size();
    std::vector<int> netDegree(static_cast<std::size_t>(offset), 0);
    for (std::size_t k = 0; k < netSegments; ++k) {
        ++netDegree[static_cast<std::size_t>(net.segments[k].a)];
        ++netDegree[static_cast<std::size_t>(net.segments[k].b)];
    }
    for (int node = 0; node < offset; ++node) {
        if (netDegree[static_cast<std::size_t>(node)] != 1) {
            continue;
        }
        const Vec2 p = net.nodes[static_cast<std::size_t>(node)];
        double best = opt.lineEndJoinM;
        int bestSeg = -1;
        double bestT = 0.0;
        for (std::size_t k = netSegments; k < lineSegmentsEnd; ++k) {
            const Segment &seg = net.segments[k];
            double t;
            const double d = project(p, net.nodes[static_cast<std::size_t>(seg.a)], net.nodes[static_cast<std::size_t>(seg.b)], t);
            if (d < best) {
                best = d;
                bestSeg = static_cast<int>(k);
                bestT = t;
            }
        }
        if (bestSeg < 0) {
            continue;
        }
        const int on = splitAt(net, bestSeg, bestT);
        const double factor = best > opt.lineJoinM ? opt.attachCostFactor : 1.0;
        net.link(node, on, factor, -1, 0, true);
        net.link(on, node, factor, -1, 0, true);
    }

    // Line segments crossing a network edge: joined at the crossing
    const std::size_t lineSegments = net.segments.size();
    for (std::size_t ls = netSegments; ls < lineSegments; ++ls) {
        for (std::size_t k = 0; k < netSegments; ++k) {
            const Segment ln = net.segments[ls], nw = net.segments[k]; // copies: splitAt may reallocate
            const Vec2 p = net.nodes[static_cast<std::size_t>(ln.a)], r = net.nodes[static_cast<std::size_t>(ln.b)] - p;
            const Vec2 q = net.nodes[static_cast<std::size_t>(nw.a)], sv = net.nodes[static_cast<std::size_t>(nw.b)] - q;
            const double den = static_cast<double>(r.x) * sv.y - static_cast<double>(r.y) * sv.x;
            if (std::abs(den) < 1e-9) {
                continue; // parallel
            }
            const Vec2 qp = q - p;
            const double t = (static_cast<double>(qp.x) * sv.y - static_cast<double>(qp.y) * sv.x) / den; // along the line
            const double u = (static_cast<double>(qp.x) * r.y - static_cast<double>(qp.y) * r.x) / den;   // along the edge
            if (t <= 0.0 || t >= 1.0 || u <= 0.0 || u >= 1.0) {
                continue;
            }
            const int onLine = splitAt(net, static_cast<int>(ls), t);
            const int onNet = splitAt(net, static_cast<int>(k), u);
            if (onLine != onNet) {
                net.link(onLine, onNet, 1.0, -1, 0, true);
                net.link(onNet, onLine, 1.0, -1, 0, true);
            }
        }
    }
}

// Where a point is connected to a segment
struct Attachment {
    int    seg;
    double t;   // position along the segment (0 = a, 1 = b)
    int    on;  // node on the graph: the segment's end node (junction) or a new split node
};

// Connects point p to the segments near it (see RouteOptions::attachSlackM):
// a node at p, linked to a node on each segment - its end node if the nearest
// point is (within 0.5 m) one of them, a junction with all its taxiways open,
// else a new node splitting the segment. Returns the node at p, -1 if the
// nearest segment is farther than maxAttachM.
int attach(Graph &graph, Vec2 p, const RouteOptions &opt, bool isStart, std::vector<Attachment> &out)
{
    struct Candidate {
        double d, t;
        int    seg;
    };
    std::vector<Candidate> cand;
    double best = opt.maxAttachM;
    for (std::size_t s = 0; s < graph.segments.size(); ++s) {
        const Segment &seg = graph.segments[s];
        double t;
        const double d = project(p, graph.nodes[static_cast<std::size_t>(seg.a)], graph.nodes[static_cast<std::size_t>(seg.b)], t);
        if (d <= opt.maxAttachM) {
            cand.push_back({d, t, static_cast<int>(s)});
            best = std::min(best, d);
        }
    }
    if (cand.empty()) {
        return -1;
    }
    std::sort(cand.begin(), cand.end(), [](const Candidate &x, const Candidate &y) { return x.d < y.d; });
    // Network edges are always candidates too (near their own nearest one), so
    // a guide line that is not joined to anything cannot cut the point off
    double bestNet = std::numeric_limits<double>::infinity();
    for (const Candidate &c : cand) {
        if (!graph.segments[static_cast<std::size_t>(c.seg)].line) {
            bestNet = c.d;
            break;
        }
    }
    const int at = graph.addNode(p);
    for (const Candidate &c : cand) {
        const bool line = graph.segments[static_cast<std::size_t>(c.seg)].line;
        const bool nearEnough = c.d <= best + opt.attachSlackM || (!line && c.d <= bestNet + opt.attachSlackM);
        const bool nearestNetwork = !line && c.d == bestNet; // taken even beyond the count limit
        if (!nearEnough || (static_cast<int>(out.size()) >= opt.maxAttachSegments && !nearestNetwork)) {
            continue;
        }
        const int on = splitAt(graph, c.seg, c.t);
        // Only the fallback (beyond the slack of the overall nearest edge): costly
        const double factor = c.d <= best + opt.attachSlackM ? opt.attachCostFactor : opt.fallbackCostFactor;
        if (isStart) {
            graph.link(at, on, factor, -1, 0, true);
        } else {
            graph.link(on, at, factor, -1, 0, true);
        }
        out.push_back({c.seg, c.t, on});
    }
    return at;
}

// Name of a stand without a trailing letter suffix of alternative positions
// ("802C" -> "802", "113X" -> "113"); unchanged if it does not end in a
// letter after a digit ("G22", "Apron").
std::string_view standBase(std::string_view name)
{
    std::size_t n = name.size();
    while (n > 0 && std::isalpha(static_cast<unsigned char>(name[n - 1]))) {
        --n;
    }
    return n > 0 && n < name.size() && std::isdigit(static_cast<unsigned char>(name[n - 1])) ? name.substr(0, n)
                                                                                                : name;
}

// Parking positions a route must not cross: all but those next to the start
// (where the aircraft is parked) and to a parking destination - the stand
// itself and its alternative positions for other aircraft sizes (within
// sameStandRadiusM, or named alike within 3 times that: 802A / 802B / 802C).
// Indices into startups.
std::vector<int> standsToAvoid(const MapGeometry &geometry, Vec2 from, const Destination &to, const RouteOptions &opt)
{
    const bool toStand = to.kind == Destination::Kind::Parking && to.valid(geometry);
    const StartupShape *dest = toStand ? &geometry.startups[static_cast<std::size_t>(to.index)] : nullptr;
    std::vector<int> stands;
    for (std::size_t i = 0; i < geometry.startups.size(); ++i) {
        const StartupShape &s = geometry.startups[i];
        if (length(s.pos - from) <= opt.sameStandRadiusM) {
            continue;
        }
        if (dest) {
            const float d = length(s.pos - dest->pos);
            if (d <= opt.sameStandRadiusM ||
                (d <= 3.0 * opt.sameStandRadiusM && !s.name.empty() && standBase(s.name) != s.name &&
                 standBase(s.name) == standBase(dest->name))) {
                continue;
            }
        }
        stands.push_back(static_cast<int>(i));
    }
    return stands;
}

// Bucket grid of points (parking positions) for "which are near this segment"
class PointGrid {
public:
    PointGrid(const MapGeometry &g, const std::vector<int> &indices, double cell) : g_(g), cell_(cell)
    {
        for (const int i : indices) {
            const Vec2 p = g.startups[static_cast<std::size_t>(i)].pos;
            cells_[key(cellOf(p.x), cellOf(p.y))].push_back(i);
        }
    }
    // Calls f(index) for each point within `radius` of segment ab
    template <typename F>
    void near(Vec2 a, Vec2 b, double radius, F &&f) const
    {
        const long long x0 = cellOf(std::min(a.x, b.x) - radius), x1 = cellOf(std::max(a.x, b.x) + radius);
        const long long y0 = cellOf(std::min(a.y, b.y) - radius), y1 = cellOf(std::max(a.y, b.y) + radius);
        for (long long cx = x0; cx <= x1; ++cx) {
            for (long long cy = y0; cy <= y1; ++cy) {
                const auto it = cells_.find(key(cx, cy));
                if (it == cells_.end()) {
                    continue;
                }
                for (const int i : it->second) {
                    double t;
                    if (project(g_.startups[static_cast<std::size_t>(i)].pos, a, b, t) < radius) {
                        f(i);
                    }
                }
            }
        }
    }

private:
    long long cellOf(double v) const { return static_cast<long long>(std::floor(v / cell_)); }
    static long long key(long long x, long long y) { return (x << 32) ^ (y & 0xffffffffLL); }
    const MapGeometry                                &g_;
    double                                            cell_;
    std::unordered_map<long long, std::vector<int>>   cells_;
};

// Every edge passing within otherStandRadiusM of one of `stands` costs
// otherStandCostM more (taxiing over another parking position).
void avoidStands(Graph &graph, const MapGeometry &geometry, const std::vector<int> &stands, const RouteOptions &opt)
{
    if (stands.empty() || opt.otherStandCostM <= 0.0) {
        return;
    }
    const PointGrid grid(geometry, stands, 64.0);
    for (std::size_t u = 0; u < graph.adj.size(); ++u) {
        for (Edge &e : graph.adj[u]) {
            bool hit = false;
            grid.near(graph.nodes[u], graph.nodes[static_cast<std::size_t>(e.to)], opt.otherStandRadiusM,
                      [&](int) { hit = true; });
            if (hit) {
                e.cost += opt.otherStandCostM;
            }
        }
    }
}

// Warning naming the parking positions in `stands` the route passes over
void addStandsPassedWarning(const MapGeometry &geometry, const std::vector<int> &stands, const RouteOptions &opt,
                            TaxiRoute &route)
{
    if (stands.empty() || route.points.size() < 2) {
        return;
    }
    const PointGrid grid(geometry, stands, 64.0);
    std::vector<int> passed;
    for (std::size_t k = 1; k < route.points.size(); ++k) {
        grid.near(route.points[k - 1], route.points[k], opt.otherStandRadiusM, [&](int i) {
            if (std::find(passed.begin(), passed.end(), i) == passed.end()) {
                passed.push_back(i);
            }
        });
    }
    if (passed.empty()) {
        return;
    }
    std::string names;
    for (const int i : passed) {
        names += (names.empty() ? "" : ", ") + parkingName(geometry.startups[static_cast<std::size_t>(i)]);
    }
    route.warnings.push_back((passed.size() == 1 ? "Crosses parking position " : "Crosses parking positions ") +
                             names + " (no way around found).");
}

// Directed edges of a graph numbered for searches whose state is the edge
// last taxied (so the direction of travel is known): id offset[u] + k is
// adj[u][k]; id count() is "at the start, not moving yet".
struct EdgeIndex {
    std::vector<int> offset; // per node, + 1 at the end
    std::vector<int> from;   // per edge id

    explicit EdgeIndex(const Graph &g) : offset(g.adj.size() + 1, 0)
    {
        for (std::size_t u = 0; u < g.adj.size(); ++u) {
            offset[u + 1] = offset[u] + static_cast<int>(g.adj[u].size());
        }
        from.resize(static_cast<std::size_t>(offset.back()));
        for (std::size_t u = 0; u < g.adj.size(); ++u) {
            for (int id = offset[u]; id < offset[u + 1]; ++id) {
                from[static_cast<std::size_t>(id)] = static_cast<int>(u);
            }
        }
    }
    int count() const { return offset.back(); }
    const Edge &edge(const Graph &g, int id) const
    {
        const int u = from[static_cast<std::size_t>(id)];
        return g.adj[static_cast<std::size_t>(u)][static_cast<std::size_t>(id - offset[static_cast<std::size_t>(u)])];
    }
    int id(int u, const Edge &e, const Graph &g) const
    {
        return offset[static_cast<std::size_t>(u)] + static_cast<int>(&e - g.adj[static_cast<std::size_t>(u)].data());
    }
    // Node reached by state `id` (start node for count())
    int node(const Graph &g, int id, int start) const { return id == count() ? start : edge(g, id).to; }
    // The edge of state `id` as a vector (zero at the start)
    Vec2 piece(const Graph &g, int id) const
    {
        if (id == count()) {
            return {};
        }
        return g.nodes[static_cast<std::size_t>(edge(g, id).to)] - g.nodes[static_cast<std::size_t>(from[static_cast<std::size_t>(id)])];
    }
};

constexpr const char *kStartsBehind = "The route starts behind the aircraft (turn around first).";
constexpr int kLoopRounds = 8; // loops ruled out per route (TurnSearch::findLoop)

// Taxiing `next` right after `piece` turns by more than the angle whose
// cosine is `minCos` (pieces under 0.5 m have no direction).
bool turnsBack(Vec2 piece, Vec2 next, float minCos)
{
    const float la = length(piece), lb = length(next);
    return la >= 0.5f && lb >= 0.5f && (piece.x * next.x + piece.y * next.y) / (la * lb) < minCos;
}

// Search states: (edge taxied last, the piece of at least kRefPieceM before
// it, stage), created as they are reached. Each next piece is checked against
// the last one and - if that is shorter than kShortPieceM - the one before
// (maxTurnDeg), so a hairpin over two short pieces or a turnaround hidden
// behind tiny stubs (joins between a line and a taxiway, split points) is
// seen; keeping that piece in the state keeps the search exact (the
// direction does not depend on which path reached a piece first). Wider
// loops: findLoop.
class TurnSearch {
public:
    static constexpr float kRefPieceM = 1.0f;
    static constexpr float kShortPieceM = 5.0f;

    // `heading`: direction the aircraft faces at the start (zero = unknown)
    TurnSearch(const Graph &g, const EdgeIndex &edges, int start, int stages, double maxTurnDeg, Vec2 heading = {})
        : g_(g), edges_(edges), start_(start), stages_(static_cast<std::uint64_t>(stages)),
          minCos_(static_cast<float>(std::cos(maxTurnDeg * std::numbers::pi / 180.0))), heading_(heading)
    {
    }
    void reset()
    {
        ids_.clear();
        edge.clear();
        lastLong.clear();
        stage.clear();
        dist.clear();
        prev.clear();
        via.clear();
    }
    // Id of the state (edge id or -1 at the start, piece before or -1, stage); new ones unreached
    int state(int edgeId, int lastLongId, int st)
    {
        const auto n = static_cast<std::uint64_t>(edges_.count()) + 1;
        const std::uint64_t key = (static_cast<std::uint64_t>(edgeId + 1) * n + static_cast<std::uint64_t>(lastLongId + 1)) * stages_ +
                                  static_cast<std::uint64_t>(st);
        const auto [it, added] = ids_.try_emplace(key, static_cast<int>(edge.size()));
        if (added) {
            edge.push_back(edgeId);
            lastLong.push_back(lastLongId);
            stage.push_back(st);
            dist.push_back(std::numeric_limits<double>::infinity());
            prev.push_back(-1);
            via.push_back(nullptr);
        }
        return it->second;
    }
    int node(int s) const
    {
        const int e = edge[static_cast<std::size_t>(s)];
        return e < 0 ? start_ : edges_.edge(g_, e).to;
    }
    // Taxiing `next` in state s turns more sharply than maxTurnDeg (turnsBack)
    // against the last edge or, after a short one, the piece before it
    bool reverses(int s, Vec2 next) const
    {
        const int e = edge[static_cast<std::size_t>(s)];
        if (e < 0 || fromStart(e)) {
            return false; // the connection from the start: see againstHeading
        }
        const Vec2 last = edges_.piece(g_, e);
        if (turnsBack(last, next, minCos_)) {
            return true;
        }
        const int before = lastLong[static_cast<std::size_t>(s)];
        return length(last) < kShortPieceM && before >= 0 && turnsBack(edges_.piece(g_, before), next, minCos_);
    }
    // Taxiing `next` in state s leaves behind the aircraft: turns more sharply
    // than maxTurnDeg from its heading (if known) - the connection from the
    // start if 5 m or longer (one a little beside the line reaches it
    // sideways), then the pieces up to the first one of kShortPieceM
    bool againstHeading(int s, Vec2 next) const
    {
        if (heading_.x == 0.0f && heading_.y == 0.0f) {
            return false;
        }
        const int e = edge[static_cast<std::size_t>(s)];
        if (e < 0) {
            return length(next) >= kShortPieceM && turnsBack(heading_, next, minCos_);
        }
        const bool early = fromStart(e) ||
                           (lastLong[static_cast<std::size_t>(s)] < 0 && length(edges_.piece(g_, e)) < kShortPieceM);
        return early && turnsBack(heading_, next, minCos_);
    }
    // The path to `target` leaves behind the aircraft (againstHeading)
    bool startsBehind(int target) const
    {
        for (int st = target; st >= 0; st = prev[static_cast<std::size_t>(st)]) {
            const int p = prev[static_cast<std::size_t>(st)];
            if (p >= 0 && via[static_cast<std::size_t>(st)] &&
                againstHeading(p, g_.nodes[static_cast<std::size_t>(node(st))] - g_.nodes[static_cast<std::size_t>(node(p))])) {
                return true;
            }
        }
        return false;
    }
    // State after taxiing `e` (one of adj[node(s)]) from state s, in stage `st`
    int follow(int s, const Edge &e, int st)
    {
        const int cur = edge[static_cast<std::size_t>(s)];
        int longer = lastLong[static_cast<std::size_t>(s)];
        if (cur >= 0 && !fromStart(cur) && length(edges_.piece(g_, cur)) >= kRefPieceM) {
            longer = cur;
        }
        return state(edges_.id(node(s), e, g_), longer, st);
    }
    // The same place in another stage
    int withStage(int s, int st)
    {
        return state(edge[static_cast<std::size_t>(s)], lastLong[static_cast<std::size_t>(s)], st);
    }
    // Turns ruled out (edge id, then edge id), see findLoop; kept across reset()
    bool banned(int s, const Edge &e) const
    {
        return !bans_.empty() && bans_.count(turnKey(edge[static_cast<std::size_t>(s)], edges_.id(node(s), e, g_))) > 0;
    }
    void ban(std::pair<int, int> turn) { bans_.insert(turnKey(turn.first, turn.second)); }
    void clearBans() { bans_.clear(); }
    void unban(std::pair<int, int> turn) { bans_.erase(turnKey(turn.first, turn.second)); }

    // A loop in the path to `target`: the route reverses its direction (more
    // than 150 degrees) within kLoopM of travel - several turns each allowed,
    // together a turnaround no aircraft taxis. Returns the sharpest turn in it
    // (edge ids) to rule out, none if the path has no loop. With the
    // aircraft's heading known, a short connection from the start (sideways
    // onto the line) does not count: reverses() checks the heading instead.
    std::optional<std::pair<int, int>> findLoop(int target) const
    {
        constexpr float kLoopM = 35.0f;
        const bool known = heading_.x != 0.0f || heading_.y != 0.0f;
        std::vector<int> ids; // edges along the path
        for (int st = target; st >= 0; st = prev[static_cast<std::size_t>(st)]) {
            const int e = edge[static_cast<std::size_t>(st)];
            const bool sideways = known && e >= 0 && fromStart(e) && length(edges_.piece(g_, e)) < kShortPieceM;
            if (e >= 0 && !sideways && (ids.empty() || ids.back() != e)) {
                ids.push_back(e);
            }
        }
        std::reverse(ids.begin(), ids.end());
        auto angle = [](Vec2 a, Vec2 b) {
            return (a.x * b.x + a.y * b.y) / (length(a) * length(b));
        };
        for (std::size_t i = 0; i < ids.size(); ++i) {
            const Vec2 a = edges_.piece(g_, ids[i]);
            if (length(a) < 1.0f) {
                continue;
            }
            float travelled = 0.0f;
            for (std::size_t j = i + 1; j < ids.size(); ++j) {
                const Vec2 b = edges_.piece(g_, ids[j]);
                if (length(b) >= 1.0f && angle(a, b) < -0.866f) {
                    // Sharpest turn between i and j
                    std::size_t best = i + 1;
                    float bestCos = 2.0f;
                    for (std::size_t k = i + 1; k <= j; ++k) {
                        const Vec2 p = edges_.piece(g_, ids[k - 1]), q = edges_.piece(g_, ids[k]);
                        if (length(p) >= 0.5f && length(q) >= 0.5f && angle(p, q) < bestCos) {
                            bestCos = angle(p, q);
                            best = k;
                        }
                    }
                    return std::make_pair(ids[best - 1], ids[best]);
                }
                travelled += length(b);
                if (travelled > kLoopM) {
                    break;
                }
            }
        }
        return std::nullopt;
    }

    // Per state (index = id)
    std::vector<int>          edge, lastLong, stage, prev;
    std::vector<double>       dist;
    std::vector<const Edge *> via;

private:
    const Graph                             &g_;
    const EdgeIndex                         &edges_;
    int                                      start_;
    std::uint64_t                            stages_;
    float                                    minCos_;
    Vec2                                     heading_;
    std::unordered_map<std::uint64_t, int>   ids_;
    std::unordered_set<std::uint64_t>        bans_;

    bool fromStart(int edgeId) const { return edges_.from[static_cast<std::size_t>(edgeId)] == start_; }

    std::uint64_t turnKey(int a, int b) const
    {
        return static_cast<std::uint64_t>(a + 1) * (static_cast<std::uint64_t>(edges_.count()) + 1) +
               static_cast<std::uint64_t>(b);
    }
};

// Connects a parking destination (node `end` at its position) also to the
// segments straight behind it: rays from the stand against its heading,
// within +- behindStandAngleDeg, up to behindStandM; on each segment hit the
// point whose ray is closest to straight behind. The hop from there rolls in
// along the stand's heading (a stand without a lead-in line otherwise only
// gets the nearest points of the segments around it, often to the side).
// Not for a stand with a line or taxiway through it (its lead-in).
// Before linkSplits (the hit points split their segments).
void attachBehind(Graph &graph, int end, double headingDeg, const RouteOptions &opt)
{
    if (opt.behindStandM <= 0.0) {
        return;
    }
    const Vec2 p = graph.nodes[static_cast<std::size_t>(end)];
    // A line or taxiway through the stand is its lead-in: nothing to add (a
    // hop from behind would run alongside it)
    for (const Segment &sg : graph.segments) {
        double t;
        if (project(p, graph.nodes[static_cast<std::size_t>(sg.a)], graph.nodes[static_cast<std::size_t>(sg.b)], t) <=
            opt.standLineM) {
            return;
        }
    }
    struct Hit {
        int    seg;
        double u;         // along the segment
        double deviation; // ray angle off straight behind (deg)
    };
    std::vector<Hit> hits;
    const auto segments = graph.segments.size(); // splitAt below adds none, but nodes
    constexpr double kStepDeg = 2.5;
    for (double off = 0.0; off <= opt.behindStandAngleDeg + 1e-9; off += kStepDeg) {
        for (const double sign : {1.0, -1.0}) {
            if (off == 0.0 && sign < 0.0) {
                continue;
            }
            const double a = (headingDeg + 180.0 + sign * off) * std::numbers::pi / 180.0;
            const double dx = std::sin(a), dy = std::cos(a);
            // First segment the ray hits
            double bestT = opt.behindStandM;
            int bestSeg = -1;
            double bestU = 0.0;
            for (std::size_t k = 0; k < segments; ++k) {
                const Segment &sg = graph.segments[k];
                const Vec2 sa = graph.nodes[static_cast<std::size_t>(sg.a)];
                const Vec2 sb = graph.nodes[static_cast<std::size_t>(sg.b)];
                const double ex = sb.x - sa.x, ey = sb.y - sa.y;
                const double den = dx * ey - dy * ex;
                if (std::abs(den) < 1e-9) {
                    continue; // parallel
                }
                const double qx = sa.x - p.x, qy = sa.y - p.y;
                const double t = (qx * ey - qy * ex) / den; // along the ray
                const double u = (qx * dy - qy * dx) / den; // along the segment
                if (t > 1.0 && t < bestT && u >= 0.0 && u <= 1.0) {
                    bestT = t;
                    bestSeg = static_cast<int>(k);
                    bestU = u;
                }
            }
            if (bestSeg < 0) {
                continue;
            }
            const auto known = std::find_if(hits.begin(), hits.end(), [&](const Hit &h) { return h.seg == bestSeg; });
            if (known == hits.end()) {
                hits.push_back({bestSeg, bestU, off}); // rays go outwards: the first hit is the straightest
            }
        }
    }
    for (const Hit &h : hits) {
        const int on = splitAt(graph, h.seg, h.u);
        graph.link(on, end, opt.attachCostFactor, -1, 0, true);
    }
}

// Arrival at a parking position: the move onto the attachment point next to
// it (the last edge before the short connection to the stand; that connection
// itself if 5 m or longer) costs extra the more it points against the stand's heading, up to arrivalAgainstHeadingCostM (all of it from 90 degrees off)
// - a stand reachable from both sides is entered the way it faces. Each node
// linked to `end` gets a copy that only the edges arriving at it lead to, with
// their direction's cost, so the drawn route still passes the original node.
void orientArrival(Graph &graph, int end, double headingDeg, const RouteOptions &opt)
{
    if (opt.arrivalAgainstHeadingCostM <= 0.0) {
        return;
    }
    const double h = headingDeg * std::numbers::pi / 180.0;
    const Vec2 want{static_cast<float>(std::sin(h)), static_cast<float>(std::cos(h))};
    std::vector<int> ons;
    for (std::size_t u = 0; u < graph.adj.size(); ++u) {
        for (const Edge &e : graph.adj[u]) {
            if (e.to == end) {
                ons.push_back(static_cast<int>(u));
            }
        }
    }
    for (const int on : ons) {
        auto &out = graph.adj[static_cast<std::size_t>(on)];
        const auto hop = std::find_if(out.begin(), out.end(), [&](const Edge &e) { return e.to == end; });
        const Edge last = *hop;
        out.erase(hop);
        // A longer hop onto the stand (no lead-in line to it) is the arrival
        // direction itself, whichever way `on` is reached
        const Vec2 hopDir = graph.nodes[static_cast<std::size_t>(end)] - graph.nodes[static_cast<std::size_t>(on)];
        const bool hopCounts = length(hopDir) >= 5.0f;
        std::vector<std::pair<int, Edge>> incoming;
        for (std::size_t u = 0; u < graph.adj.size(); ++u) {
            for (const Edge &e : graph.adj[u]) {
                if (e.to == on) {
                    incoming.emplace_back(static_cast<int>(u), e);
                }
            }
        }
        const int arrived = graph.addNode(graph.nodes[static_cast<std::size_t>(on)]);
        for (auto [u, e] : incoming) {
            const Vec2 d = hopCounts ? hopDir
                                     : graph.nodes[static_cast<std::size_t>(on)] - graph.nodes[static_cast<std::size_t>(u)];
            const float len = length(d);
            if (len > 0.01f) {
                const double cosAngle = (d.x * want.x + d.y * want.y) / len;
                e.cost += opt.arrivalAgainstHeadingCostM * std::min(1.0, 1.0 - cosAngle); // all of it from 90 deg off
            }
            e.to = arrived;
            graph.adj[static_cast<std::size_t>(u)].push_back(e);
        }
        graph.adj[static_cast<std::size_t>(arrived)].push_back(last);
    }
}

// Direction the aircraft faces at `from` for TurnSearch: zero if unknown or
// at a parking position (it may be pushed back from there).
Vec2 startHeading(const MapGeometry &geometry, Vec2 from, const RouteOptions &opt)
{
    if (!opt.startHeadingDeg) {
        return {};
    }
    for (const auto &s : geometry.startups) {
        if (length(s.pos - from) <= opt.sameStandRadiusM) {
            return {};
        }
    }
    const double h = *opt.startHeadingDeg * std::numbers::pi / 180.0;
    return {static_cast<float>(std::sin(h)), static_cast<float>(std::cos(h))};
}

// Parking positions at the ends of a route: a parking destination and the
// stands within sameStandRadiusM of the start (where the aircraft is parked).
std::vector<Vec2> routeStandPoints(const MapGeometry &geometry, Vec2 from, const Destination &to, const RouteOptions &opt)
{
    std::vector<Vec2> points;
    if (to.kind == Destination::Kind::Parking && to.valid(geometry)) {
        points.push_back(to.position(geometry));
    }
    for (const auto &s : geometry.startups) {
        if (length(s.pos - from) <= opt.sameStandRadiusM) {
            points.push_back(s.pos);
        }
    }
    return points;
}

// The graph to plan on: the taxi network with the guide lines near `from`
// and `to` merged in, or - without a network - the guide lines alone; plain
// yellow lines through `standPoints` count as guide lines (isStandLine).
// Sets route.source; false (and route.error) if there is neither.
bool buildGraph(const aptdat::Airport &airport, const MapGeometry &geometry, Vec2 from, Vec2 to,
                const std::vector<Vec2> &standPoints, const RouteOptions &opt, Graph &graph, TaxiRoute &route)
{
    if (!airport.taxiEdges.empty()) {
        graph = networkGraph(airport, geometry, opt);
        route.source = TaxiRoute::Source::Network;
        if (!graph.segments.empty()) {
            // Guide lines near start and destination (stand lead-in lines)
            std::vector<Bounds> areas(2);
            for (int i = 0; i < 2; ++i) {
                const Vec2 c = i == 0 ? from : to;
                const auto r = static_cast<float>(opt.lineRegionM);
                areas[static_cast<std::size_t>(i)].add(Vec2{c.x - r, c.y - r});
                areas[static_cast<std::size_t>(i)].add(Vec2{c.x + r, c.y + r});
            }
            mergeLines(graph, linesGraph(geometry, opt, areas, standPoints), opt, geometry.startups);
        }
    }
    if (graph.segments.empty()) {
        graph = linesGraph(geometry, opt, {}, standPoints);
        route.source = TaxiRoute::Source::Lines;
    }
    if (graph.segments.empty()) {
        route.error = "This airport has no taxi route network and no taxi lines.";
        return false;
    }
    return true;
}

// Points, length, taxiway names and narrow taxiways of a path: nodes, and
// the edge reaching each (edges[0] unused; nullptr = none, e.g. a step
// between search phases at the same node).
void fillPath(const Graph &graph, const std::vector<int> &path, const std::vector<const Edge *> &edges,
              const RouteOptions &opt, TaxiRoute &route)
{
    for (std::size_t i = 0; i < path.size(); ++i) {
        const auto v = static_cast<std::size_t>(path[i]);
        if (route.points.empty() || (edges[i] && length(graph.nodes[v] - route.points.back()) > 0.01f)) {
            route.points.push_back(graph.nodes[v]); // not twice (zero-length connections)
        }
        if (i == 0 || !edges[i]) {
            continue;
        }
        const Edge &e = *edges[i];
        route.lengthM += e.length;
        // Named edges only if really taxied along (attaching at a junction
        // leaves zero-length pieces of the neighbouring taxiway)
        if (e.name < 0 || e.length < 1.0) {
            continue;
        }
        const std::string &name = graph.names[static_cast<std::size_t>(e.name)];
        if (route.taxiways.empty() || route.taxiways.back() != name) {
            route.taxiways.push_back(name);
        }
        if (opt.aircraftClass && e.width && e.width < opt.aircraftClass &&
            std::find(route.narrowTaxiways.begin(), route.narrowTaxiways.end(), name) == route.narrowTaxiways.end()) {
            route.narrowTaxiways.push_back(name);
        }
    }
}

// Warning for a parking position meant for a smaller class than the aircraft's
void addStandWarning(const MapGeometry &geometry, const Destination &to, const RouteOptions &opt, TaxiRoute &route)
{
    if (route.ok && opt.aircraftClass && to.kind == Destination::Kind::Parking) {
        const char stand = geometry.startups[static_cast<std::size_t>(to.index)].widthClass;
        if (stand >= 'A' && stand <= 'F' && stand < opt.aircraftClass) {
            route.warnings.push_back(to.name(geometry) + " is for aircraft up to class " + stand +
                                     "; this aircraft is class " + opt.aircraftClass + ".");
        }
    }
}

std::string_view trim(std::string_view s)
{
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) {
        s.remove_prefix(1);
    }
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) {
        s.remove_suffix(1);
    }
    return s;
}

// Taxiway `name` is meant by `entry`: equal ignoring case, or one of its "/"
// parts ("09" of the runway "09/27")
bool taxiwayMatches(std::string_view name, std::string_view entry)
{
    if (equalsIgnoreCase(name, entry)) {
        return true;
    }
    if (name.find('/') == std::string_view::npos) {
        return false;
    }
    for (std::size_t p = 0;;) {
        const std::size_t q = name.find('/', p);
        if (equalsIgnoreCase(trim(name.substr(p, q == std::string_view::npos ? q : q - p)), entry)) {
            return true;
        }
        if (q == std::string_view::npos) {
            return false;
        }
        p = q + 1;
    }
}

std::string joined(const std::vector<std::string> &list)
{
    std::string s;
    for (const auto &x : list) {
        s += (s.empty() ? "" : ", ") + x;
    }
    return s;
}

} // namespace

namespace {

// Entering the destination runway in its takeoff direction: which route pieces
// may be the final entry, and which may follow it on the runway.
class RunwayEntry {
public:
    RunwayEntry(const MapGeometry &geometry, const Destination &to, const RouteOptions &opt)
        : minCos_(static_cast<float>(std::cos(opt.maxRunwayEntryDeg * std::numbers::pi / 180.0)))
    {
        if (to.kind != Destination::Kind::Runway || !to.valid(geometry) || opt.maxRunwayEntryDeg >= 180.0) {
            return;
        }
        const auto &r = geometry.runways[static_cast<std::size_t>(to.index / 2)];
        const auto end = static_cast<std::size_t>(to.index % 2);
        end_ = r.ends[end];
        const Vec2 d = r.ends[1 - end] - end_;
        length_ = length(d);
        if (length_ > 1.0f) {
            dir_ = d * (1.0f / length_);
            halfWidth_ = r.widthM * 0.5f;
            active_ = true;
        }
    }
    bool active() const { return active_; }
    // On the runway or right next to it
    bool inside(Vec2 p) const
    {
        constexpr float kSideM = 15.0f, kBeforeM = 60.0f;
        const float along = this->along(p);
        return along > -kBeforeM && along < length_ && std::abs(across(p)) < halfWidth_ + kSideM;
    }
    // a (outside) -> b (inside) may be the final entry
    bool enters(Vec2 a, Vec2 b) const { return !against(b - a); }
    // a -> b (both inside) may follow the entry
    bool continues(Vec2 a, Vec2 b) const { return length(b - a) < 1.0f || !against(b - a); }
    // A connection from p back to the runway's end point may (the network or
    // the turn-on line meets the runway a little past it)
    bool nearEnd(Vec2 p) const { return along(p) < 150.0f; }
    // On the centreline, next to the end: as good as the end point itself
    bool linedUp(Vec2 p) const
    {
        const float a = along(p);
        return a > -1.0f && a < 100.0f && std::abs(across(p)) < 2.5f;
    }

private:
    Vec2  end_{}, dir_{};
    float length_ = 0.0f, halfWidth_ = 0.0f;
    float minCos_;
    bool  active_ = false;

    float along(Vec2 p) const { return (p.x - end_.x) * dir_.x + (p.y - end_.y) * dir_.y; }
    float across(Vec2 p) const { return (p.x - end_.x) * dir_.y - (p.y - end_.y) * dir_.x; }
    bool  against(Vec2 d) const { return d.x * dir_.x + d.y * dir_.y < minCos_ * length(d); }
};

// How a search treats the destination runway: entered as RunwayEntry allows,
// crossing it before is fine / not even touched before; or no rule at all.
enum class EntryRule { CrossingAllowed, NoCrossing, Off };

// Runs `plan(rule)` (sets `target` and `turns`) and rules out loops (turning
// around over several turns): the sharpest turn of one is banned, then again.
// A route that keeps its loop does not count as entering the runway the right
// way: the next rule is tried - unless the loop stays without any rule too (it
// has nothing to do with the runway then). Returns the rule of the result, none if there
// is no route.
template <class Plan>
std::optional<EntryRule> planWithoutLoops(TurnSearch &states, const int &target, bool &turns, bool entryKnown,
                                          const Plan &plan)
{
    std::optional<EntryRule> loops; // first rule with a route, but a loop in it
    for (const EntryRule rule : {EntryRule::CrossingAllowed, EntryRule::NoCrossing, EntryRule::Off}) {
        if (rule != EntryRule::Off && !entryKnown) {
            continue;
        }
        states.clearBans();
        if (!plan(rule)) {
            continue;
        }
        bool looping = false;
        for (int round = 0; !turns; ++round) {
            const auto loop = states.findLoop(target);
            if (!loop) {
                break;
            }
            if (round == kLoopRounds) {
                looping = true;
                break;
            }
            states.ban(*loop);
            if (!plan(rule) || turns) { // no way around it
                looping = true;
                if (rule == EntryRule::Off) { // keep the loop
                    states.unban(*loop);
                    plan(rule);
                    turns = true;
                }
                break;
            }
        }
        if (looping && rule != EntryRule::Off) {
            loops = loops ? loops : rule;
            continue;
        }
        if (looping && loops) {
            states.clearBans();
            plan(*loops);
            return loops;
        }
        return rule;
    }
    return std::nullopt;
}

// planTaxiRoute; `arrivalHeadingDeg`: heading of a parking position at `to` (see orientArrival)
TaxiRoute planRoute(const aptdat::Airport &airport, const MapGeometry &geometry, Vec2 from, Vec2 to,
                    const RouteOptions &opt, std::optional<double> arrivalHeadingDeg, const Destination &toStand)
{
    TaxiRoute route;
    route.aircraftClass = opt.aircraftClass;
    Graph graph;
    if (!buildGraph(airport, geometry, from, to, routeStandPoints(geometry, from, toStand, opt), opt, graph, route)) {
        return route;
    }

    std::vector<Attachment> startAt, endAt;
    const int start = attach(graph, from, opt, true, startAt);
    if (start < 0) {
        route.error = "The aircraft is too far from the taxiways.";
        return route;
    }
    const int end = attach(graph, to, opt, false, endAt);
    if (end < 0) {
        route.error = "The destination is too far from the taxiways.";
        return route;
    }
    if (arrivalHeadingDeg) {
        attachBehind(graph, end, *arrivalHeadingDeg, opt);
    }
    // Split points (joins, crossings, start / end) connected along their segments;
    // also covers start and end on one segment
    linkSplits(graph);
    if (arrivalHeadingDeg) {
        orientArrival(graph, end, *arrivalHeadingDeg, opt);
    }
    const std::vector<int> avoid = standsToAvoid(geometry, from, toStand, opt);
    avoidStands(graph, geometry, avoid, opt);

    // Dijkstra over the edges taxied (direction of travel known, TurnSearch);
    // with `limit` taxiways narrower than that class are closed, with
    // `noTurns` turning back on the spot is (an aircraft does not reverse)
    const EdgeIndex edgeIndex(graph);
    // Stage 1: the destination runway is entered for good (RunwayEntry), only
    // used with `entryRule`
    const RunwayEntry entry(geometry, toStand, opt);
    const bool entryKnown = entry.active() && !entry.inside(from);
    TurnSearch states(graph, edgeIndex, start, 2, opt.maxTurnDeg, startHeading(geometry, from, opt));
    int target = -1;
    auto search = [&](char limit, bool noTurns, EntryRule rule) {
        const bool entryRule = rule != EntryRule::Off;
        states.reset();
        target = -1;
        using Item = std::pair<double, int>;
        std::priority_queue<Item, std::vector<Item>, std::greater<>> queue;
        const int first = states.state(-1, -1, 0);
        states.dist[static_cast<std::size_t>(first)] = 0.0;
        queue.push({0.0, first});
        while (!queue.empty()) {
            const auto [d, s] = queue.top();
            queue.pop();
            if (d > states.dist[static_cast<std::size_t>(s)]) {
                continue;
            }
            const int u = states.node(s);
            const int stage = states.stage[static_cast<std::size_t>(s)];
            const Vec2 here = graph.nodes[static_cast<std::size_t>(u)];
            if (entryRule ? stage == 1 && (u == end || entry.linedUp(here)) : u == end) {
                target = s;
                return true;
            }
            for (const Edge &e : graph.adj[static_cast<std::size_t>(u)]) {
                if (limit && e.width && e.width < limit) {
                    continue; // too narrow for the aircraft
                }
                const Vec2 there = graph.nodes[static_cast<std::size_t>(e.to)];
                const Vec2 piece = there - here;
                if (noTurns && (states.reverses(s, piece) || states.banned(s, e))) {
                    continue;
                }
                const double back = states.againstHeading(s, piece) ? opt.startTurnBackCostM : 0.0;
                auto relax = [&](int nextStage, double extra = 0.0) {
                    const int t = states.follow(s, e, nextStage);
                    const double nd = d + e.cost + back + extra;
                    if (nd < states.dist[static_cast<std::size_t>(t)]) {
                        states.dist[static_cast<std::size_t>(t)] = nd;
                        states.prev[static_cast<std::size_t>(t)] = s;
                        states.via[static_cast<std::size_t>(t)] = &e;
                        queue.push({nd, t});
                    }
                };
                if (stage == 0) {
                    if (rule != EntryRule::NoCrossing || !entry.inside(there)) {
                        relax(0); // elsewhere, or crossing the runway
                    }
                    if (entryRule && !entry.inside(here) && entry.inside(there) && entry.enters(here, there)) {
                        relax(1);
                    }
                } else if (entry.inside(there)) {
                    if (entry.continues(here, there)) {
                        relax(1);
                    } else if (e.to == end && entry.nearEnd(here)) {
                        relax(1, opt.arrivalAgainstHeadingCostM); // rather onto the centreline, if there is a way
                    }
                }
            }
        }
        return false;
    };
    const char limit = route.source == TaxiRoute::Source::Network ? opt.aircraftClass : 0;
    route.sizeChecked = true;
    bool turns = false;
    // Without turning back (first the aircraft's size, then any); then with
    auto plan = [&](EntryRule rule) {
        turns = false;
        route.sizeChecked = true;
        if (search(limit, true, rule)) {
            return true;
        }
        if (rule != EntryRule::Off) {
            return false;
        }
        if ((turns = search(limit, false, rule))) {
            return true;
        }
        if (!limit) {
            return false;
        }
        route.sizeChecked = false; // only possible over taxiways too narrow for the aircraft
        return search(0, true, rule) || (turns = search(0, false, rule));
    };
    const auto planned = planWithoutLoops(states, target, turns, entryKnown, plan);
    if (!planned) {
        route.error = "No connection along the taxiways to the destination.";
        return route;
    }
    const bool wrongEntry = entryKnown && *planned == EntryRule::Off;
    if (states.startsBehind(target)) {
        route.warnings.push_back(kStartsBehind);
    }
    if (turns) {
        route.warnings.push_back("The route turns back on the spot (no other way found).");
    }
    if (wrongEntry) {
        route.warnings.push_back("Enters " + toStand.name(geometry) + " against the takeoff direction (no other way found).");
    }
    if (route.source == TaxiRoute::Source::Lines) {
        route.sizeChecked = opt.aircraftClass == 0; // the lines carry no width classes
    }

    std::vector<int> path;
    std::vector<const Edge *> edges;
    for (int st = target; st >= 0; st = states.prev[static_cast<std::size_t>(st)]) {
        path.push_back(states.node(st));
        edges.push_back(states.via[static_cast<std::size_t>(st)]);
    }
    std::reverse(path.begin(), path.end());
    std::reverse(edges.begin(), edges.end());
    fillPath(graph, path, edges, opt, route);
    route.ok = true;
    addStandsPassedWarning(geometry, avoid, opt, route);
    return route;
}

} // namespace

TaxiRoute planTaxiRoute(const aptdat::Airport &airport, const MapGeometry &geometry, Vec2 from, Vec2 to,
                        const RouteOptions &opt)
{
    return planRoute(airport, geometry, from, to, opt, std::nullopt, {});
}

// Heading of a parking destination (arrival direction), none for a runway end
static std::optional<double> arrivalHeading(const MapGeometry &geometry, const Destination &to)
{
    if (to.kind != Destination::Kind::Parking) {
        return std::nullopt;
    }
    return geometry.startups[static_cast<std::size_t>(to.index)].headingDeg;
}

TaxiRoute planTaxiRouteTo(const aptdat::Airport &airport, const MapGeometry &geometry, Vec2 from,
                          const Destination &to, const RouteOptions &opt)
{
    if (!to.valid(geometry)) {
        TaxiRoute route;
        route.error = "No destination.";
        return route;
    }
    TaxiRoute route = planRoute(airport, geometry, from, to.position(geometry), opt, arrivalHeading(geometry, to), to);
    addStandWarning(geometry, to, opt, route);
    return route;
}

ManualRouteSpec parseManualRoute(const MapGeometry &geometry, std::string_view text)
{
    std::vector<std::string_view> entries;
    for (std::size_t p = 0; p <= text.size();) {
        const std::size_t q = std::min(text.find(',', p), text.size());
        const std::string_view e = trim(text.substr(p, q - p));
        if (!e.empty()) {
            entries.push_back(e);
        }
        p = q + 1;
    }
    ManualRouteSpec spec;
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const std::string_view e = entries[i];
        const bool last = i + 1 == entries.size();
        if (last) {
            if (const Destination d = findDestination(geometry, e)) {
                spec.destination = d;
                break;
            }
        }
        const auto it = std::find_if(geometry.taxiEdges.begin(), geometry.taxiEdges.end(), [&](const TaxiEdgeShape &t) {
            return !t.name.empty() && taxiwayMatches(t.name, e);
        });
        if (it != geometry.taxiEdges.end()) {
            spec.taxiways.push_back(it->name);
        } else if (last) {
            spec.incomplete = e;
        } else {
            spec.unknown.emplace_back(e);
        }
    }
    return spec;
}

TaxiRoute planManualRoute(const aptdat::Airport &airport, const MapGeometry &geometry, Vec2 from,
                          const ManualRouteSpec &spec, const RouteOptions &opt)
{
    TaxiRoute route;
    route.aircraftClass = opt.aircraftClass;
    const bool hasDest = spec.destination.valid(geometry);
    auto addIncompleteWarning = [&] {
        if (!spec.incomplete.empty()) {
            route.warnings.push_back("\"" + spec.incomplete + "\": no taxiway, runway or parking position of that name.");
        }
    };
    if (!spec.unknown.empty()) {
        route.error = (spec.unknown.size() == 1 ? "No taxiway named " : "No taxiways named ") + joined(spec.unknown) + ".";
        return route;
    }
    if (spec.taxiways.empty()) {
        if (hasDest) {
            return planTaxiRouteTo(airport, geometry, from, spec.destination, opt);
        }
        route.error = spec.incomplete.empty()
                          ? "Enter taxiways, then a runway or parking position."
                          : "No taxiway, runway or parking position named \"" + spec.incomplete + "\".";
        return route;
    }

    Graph graph;
    if (!buildGraph(airport, geometry, from, hasDest ? spec.destination.position(geometry) : from,
                    routeStandPoints(geometry, from, hasDest ? spec.destination : Destination{}, opt), opt, graph,
                    route)) {
        return route;
    }
    if (route.source != TaxiRoute::Source::Network) {
        route.error = "This airport has no taxi route network (no taxiway names).";
        return route;
    }
    std::vector<Attachment> startAt, endAt;
    const int start = attach(graph, from, opt, true, startAt);
    if (start < 0) {
        route.error = "The aircraft is too far from the taxiways.";
        return route;
    }
    int end = -1;
    if (hasDest) {
        end = attach(graph, spec.destination.position(geometry), opt, false, endAt);
        if (end < 0) {
            route.error = "The destination is too far from the taxiways.";
            return route;
        }
        if (const auto heading = arrivalHeading(geometry, spec.destination)) {
            attachBehind(graph, end, *heading, opt);
        }
    }
    linkSplits(graph);
    if (hasDest) {
        if (const auto heading = arrivalHeading(geometry, spec.destination)) {
            orientArrival(graph, end, *heading, opt);
        }
    }
    const std::vector<int> avoid = standsToAvoid(geometry, from, hasDest ? spec.destination : Destination{}, opt);
    avoidStands(graph, geometry, avoid, opt);

    // Search over (node, stage). Per taxiway k (0-based) three stages:
    // 3k on the way to it (other taxiways allowed: gaps between the entered
    // ones are filled), 3k + 1 joined, 3k + 2 taxied along it (only then may
    // the way to the next one begin, so a taxiway is not "used" at the very
    // node it was joined - one-way edges against the way entered give no
    // route along it). 3L: to the destination. Joining is a free step at a
    // node where the taxiway leaves. 3L + 1: the destination runway is entered
    // for good (RunwayEntry), only used with `entryRule`.
    const int L = static_cast<int>(spec.taxiways.size());
    const int P = 3 * L + 2;
    std::vector<std::vector<char>> matches(static_cast<std::size_t>(L), std::vector<char>(graph.names.size(), 0));
    for (int k = 0; k < L; ++k) {
        for (std::size_t n = 0; n < graph.names.size(); ++n) {
            if (taxiwayMatches(graph.names[n], spec.taxiways[static_cast<std::size_t>(k)])) {
                matches[static_cast<std::size_t>(k)][n] = 1;
            }
        }
    }
    auto onTaxiway = [&](int u, int k) { // k: 0-based
        const auto &m = matches[static_cast<std::size_t>(k)];
        return std::any_of(graph.adj[static_cast<std::size_t>(u)].begin(), graph.adj[static_cast<std::size_t>(u)].end(),
                           [&](const Edge &e) { return e.name >= 0 && m[static_cast<std::size_t>(e.name)]; });
    };
    constexpr double kClosed = std::numeric_limits<double>::infinity();
    // Cost of `e` in `stage` (infinite: not allowed) and the stage it leads to
    auto cost = [&](const Edge &e, int stage, int &next) {
        next = stage;
        const int k = stage / 3;
        if (stage < 3 * L && stage % 3 != 0) {
            next = 3 * k + 2;
            if (e.name >= 0) {
                return matches[static_cast<std::size_t>(k)][static_cast<std::size_t>(e.name)] ? e.cost : kClosed;
            }
            // Unnamed network pieces belong to the taxiway; lines / connections do not
            return e.line ? kClosed : e.cost;
        }
        // In a gap everything but the taxiway sought costs more - unnamed
        // pieces too (joins, painted curves at junctions), or they would be
        // cheaper than a taxiway not entered and the route would hop onto them
        if (e.name < 0) {
            return e.cost * opt.offListCostFactor;
        }
        if (stage >= 3 * L) { // to the destination: along the last taxiway, others cost more
            return matches[static_cast<std::size_t>(L - 1)][static_cast<std::size_t>(e.name)] ? e.cost
                                                                                              : e.cost * opt.offListCostFactor;
        }
        // On the way to taxiway k: not along it yet (that is stage 3k + 1 / 2;
        // equal cost here would leave it joined where it was only reached,
        // unable to move on), other taxiways cost more
        return matches[static_cast<std::size_t>(k)][static_cast<std::size_t>(e.name)] ? kClosed
                                                                                      : e.cost * opt.offListCostFactor;
    };

    // States: TurnSearch with the stage, so turning back on the spot can be
    // excluded (first try; allowed only if there is no other way)
    const EdgeIndex edgeIndex(graph);
    TurnSearch states(graph, edgeIndex, start, P, opt.maxTurnDeg, startHeading(geometry, from, opt));
    const RunwayEntry entry(geometry, hasDest ? spec.destination : Destination{}, opt);
    const bool entryKnown = entry.active() && !entry.inside(from);
    int target = -1, maxStage = 0;
    auto search = [&](bool noTurns, EntryRule rule) {
        const bool entryRule = rule != EntryRule::Off;
        states.reset();
        target = -1;
        maxStage = 0;
        using Item = std::pair<double, int>;
        std::priority_queue<Item, std::vector<Item>, std::greater<>> queue;
        const int first = states.state(-1, -1, 0);
        states.dist[static_cast<std::size_t>(first)] = 0.0;
        queue.push({0.0, first});
        auto relax = [&](int fromState, int toState, double d, const Edge *e) {
            if (d < states.dist[static_cast<std::size_t>(toState)]) {
                states.dist[static_cast<std::size_t>(toState)] = d;
                states.prev[static_cast<std::size_t>(toState)] = fromState;
                states.via[static_cast<std::size_t>(toState)] = e;
                queue.push({d, toState});
            }
        };
        while (!queue.empty()) {
            const auto [d, s] = queue.top();
            queue.pop();
            if (d > states.dist[static_cast<std::size_t>(s)]) {
                continue;
            }
            const int stage = states.stage[static_cast<std::size_t>(s)];
            const int u = states.node(s);
            maxStage = std::max(maxStage, stage);
            const Vec2 here = graph.nodes[static_cast<std::size_t>(u)];
            const bool entered = stage == 3 * L + 1;
            const bool there = !hasDest     ? stage == 3 * L - 2
                               : entryRule ? entered && (u == end || entry.linedUp(here))
                                           : u == end && stage == 3 * L;
            if (there) {
                target = s;
                return true;
            }
            // Join taxiway k where it leaves; after taxiing along it, on to the next one (or the destination)
            if ((stage < 3 * L && stage % 3 == 0 && onTaxiway(u, stage / 3)) ||
                (stage % 3 == 2 && (stage + 1 < 3 * L || hasDest))) {
                relax(s, states.withStage(s, stage + 1), d, nullptr);
            }
            for (const Edge &e : graph.adj[static_cast<std::size_t>(u)]) {
                const Vec2 to = graph.nodes[static_cast<std::size_t>(e.to)];
                const Vec2 piece = to - here;
                if (noTurns && (states.reverses(s, piece) || states.banned(s, e))) {
                    continue;
                }
                int next;
                const double c = cost(e, stage, next) + (states.againstHeading(s, piece) ? opt.startTurnBackCostM : 0.0);
                if (c >= kClosed) {
                    continue;
                }
                if (!entered) {
                    if (rule != EntryRule::NoCrossing || !entry.inside(to)) {
                        relax(s, states.follow(s, e, next), d + c, &e);
                    }
                    // Final entry: on the last taxiway or after it
                    if (entryRule && next >= 3 * L - 1 && !entry.inside(here) && entry.inside(to) && entry.enters(here, to)) {
                        relax(s, states.follow(s, e, 3 * L + 1), d + c, &e);
                    }
                } else if (entry.inside(to)) {
                    if (entry.continues(here, to)) {
                        relax(s, states.follow(s, e, next), d + c, &e);
                    } else if (e.to == end && entry.nearEnd(here)) {
                        relax(s, states.follow(s, e, next), d + c + opt.arrivalAgainstHeadingCostM, &e);
                    }
                }
            }
        }
        return false;
    };
    bool turns = false;
    auto plan = [&](EntryRule rule) {
        turns = false;
        return search(true, rule) || (rule == EntryRule::Off && (turns = search(false, rule)));
    };
    const auto planned = planWithoutLoops(states, target, turns, entryKnown, plan);
    const bool wrongEntry = entryKnown && planned == EntryRule::Off;
    if (target < 0) {
        const auto name = [&](int k) { return spec.taxiways[static_cast<std::size_t>(k)]; }; // 0-based
        const int k = maxStage / 3;
        if (maxStage < 3 * L && maxStage % 3 == 0) {
            route.error = k == 0 ? "Taxiway " + name(0) + " cannot be reached from the aircraft."
                                 : "No connection from " + name(k - 1) + " to " + name(k) + " (mind one-way taxiways).";
        } else if (maxStage < 3 * L && maxStage % 3 == 1) {
            route.error = "Taxiway " + name(k) + " cannot be taxied from where it is reached (mind one-way taxiways).";
        } else {
            route.error = "No connection from " + spec.taxiways.back() + " to " + spec.destination.name(geometry) +
                          " (mind one-way taxiways).";
        }
        return route;
    }

    std::vector<int> path;
    std::vector<const Edge *> edges;
    for (int st = target; st >= 0; st = states.prev[static_cast<std::size_t>(st)]) {
        path.push_back(states.node(st));
        edges.push_back(states.via[static_cast<std::size_t>(st)]);
    }
    std::reverse(path.begin(), path.end());
    std::reverse(edges.begin(), edges.end());
    fillPath(graph, path, edges, opt, route);
    route.ok = true;
    route.sizeChecked = route.narrowTaxiways.empty();
    addStandsPassedWarning(geometry, avoid, opt, route);
    if (states.startsBehind(target)) {
        route.warnings.push_back(kStartsBehind);
    }
    if (turns) {
        route.warnings.push_back("The route turns back on the spot (no other way found).");
    }
    if (wrongEntry) {
        route.warnings.push_back("Enters " + spec.destination.name(geometry) +
                                 " against the takeoff direction (no other way found).");
    }

    // Taxiways taken that were not entered
    std::vector<std::string> others;
    for (const auto &t : route.taxiways) {
        const bool entered = std::any_of(spec.taxiways.begin(), spec.taxiways.end(),
                                         [&](const std::string &e) { return taxiwayMatches(t, e); });
        if (!entered && std::find(others.begin(), others.end(), t) == others.end()) {
            others.push_back(t);
        }
    }
    if (!others.empty()) {
        route.warnings.push_back("Also via " + joined(others) + " (not entered).");
    }
    if (hasDest) {
        addStandWarning(geometry, spec.destination, opt, route);
    } else {
        route.toDestination = false;
        for (const auto &t : geometry.taxiEdges) {
            if (taxiwayMatches(t.name, spec.taxiways.back())) {
                route.openTaxiway.push_back(t.a);
                route.openTaxiway.push_back(t.b);
            }
        }
    }
    addIncompleteWarning();
    return route;
}

} // namespace aptmap
