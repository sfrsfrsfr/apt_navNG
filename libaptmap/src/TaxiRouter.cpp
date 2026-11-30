#include "aptmap/TaxiRouter.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <numeric>
#include <queue>
#include <unordered_map>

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

// Guide lines as a graph: polyline vertices, an end close to another line
// joins it (T-junctions), points closer than lineMergeM are merged.
Graph linesGraph(const MapGeometry &g, const RouteOptions &opt, const std::vector<Bounds> &areas = {})
{
    std::vector<const std::vector<Vec2> *> polys;
    std::vector<Bounds> polyBounds;
    for (const auto &l : g.lines) {
        const bool inArea = areas.empty() || std::any_of(areas.begin(), areas.end(),
                                                         [&](const Bounds &b) { return b.intersects(l.bounds); });
        if (l.guide && l.points.size() >= 2 && inArea) {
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
    for (std::size_t i = 0; i < polys.size(); ++i) {
        const auto &pi = *polys[i];
        for (const std::size_t end : {std::size_t{0}, pi.size() - 1}) {
            const Vec2 p = pi[end];
            double best = opt.lineSnapM;
            std::size_t bj = 0, bk = 0;
            double bt = 0.0;
            bool found = false;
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
                    double t;
                    const double d = project(p, pj[k], pj[k + 1], t);
                    if (d < best) {
                        best = d;
                        bj = j;
                        bk = k;
                        bt = t;
                        found = true;
                    }
                }
            }
            if (!found) {
                continue;
            }
            const auto &pj = *polys[bj];
            const Vec2 q = pj[bk] + (pj[bk + 1] - pj[bk]) * static_cast<float>(bt);
            const int node = static_cast<int>(raw.size());
            raw.push_back(q);
            splits[bj][bk].push_back({bt, node});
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
// edge to that edge.
void mergeLines(Graph &net, const Graph &lines, const RouteOptions &opt)
{
    const auto netSegments = net.segments.size();
    const int offset = static_cast<int>(net.nodes.size());
    for (const Vec2 p : lines.nodes) {
        net.addNode(p);
    }
    // Line segments running along a one-way network edge are one-way the same
    // way (the painted line beside an exit lane must not be driven backwards)
    std::vector<std::size_t> oneWayEdges;
    for (std::size_t k = 0; k < netSegments; ++k) {
        if (net.segments[k].oneWay) {
            oneWayEdges.push_back(k);
        }
    }
    for (const Segment &s : lines.segments) {
        int a = s.a + offset, b = s.b + offset;
        bool oneWay = false;
        const Vec2 pa = lines.nodes[static_cast<std::size_t>(s.a)], pb = lines.nodes[static_cast<std::size_t>(s.b)];
        const Vec2 d = pb - pa, mid = (pa + pb) * 0.5f;
        const float len = length(d);
        for (const std::size_t k : oneWayEdges) {
            const Segment &e = net.segments[k];
            const Vec2 ea = net.nodes[static_cast<std::size_t>(e.a)], eb = net.nodes[static_cast<std::size_t>(e.b)];
            const Vec2 ed = eb - ea;
            const float elen = length(ed);
            double t;
            if (len < 1e-3f || elen < 1e-3f || project(mid, ea, eb, t) > opt.lineAlongOneWayM) {
                continue;
            }
            const float cosAngle = (d.x * ed.x + d.y * ed.y) / (len * elen);
            if (std::abs(cosAngle) < 0.9f) {
                continue; // crossing, not running along
            }
            oneWay = true;
            if (cosAngle < 0.0f) {
                std::swap(a, b); // the line was drawn against the edge's direction
            }
            break;
        }
        net.addSegment(a, b, oneWay, opt.lineCostFactor, -1, 0, true);
    }
    // Line points near a network edge (dead ends from farther away)
    std::vector<int> degree(lines.nodes.size(), 0);
    for (const Segment &s : lines.segments) {
        ++degree[static_cast<std::size_t>(s.a)];
        ++degree[static_cast<std::size_t>(s.b)];
    }
    for (std::size_t i = 0; i < lines.nodes.size(); ++i) {
        const Vec2 p = lines.nodes[i];
        double best = degree[i] <= 1 ? opt.lineEndJoinM : opt.lineJoinM;
        int bestSeg = -1;
        double bestT = 0.0;
        for (std::size_t k = 0; k < netSegments; ++k) {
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

// The graph to plan on: the taxi network with the guide lines near `from`
// and `to` merged in, or - without a network - the guide lines alone.
// Sets route.source; false (and route.error) if there is neither.
bool buildGraph(const aptdat::Airport &airport, const MapGeometry &geometry, Vec2 from, Vec2 to,
                const RouteOptions &opt, Graph &graph, TaxiRoute &route)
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
            mergeLines(graph, linesGraph(geometry, opt, areas), opt);
        }
    }
    if (graph.segments.empty()) {
        graph = linesGraph(geometry, opt);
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
        if (route.points.empty() || i == 0 || edges[i]) {
            route.points.push_back(graph.nodes[v]);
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

TaxiRoute planTaxiRoute(const aptdat::Airport &airport, const MapGeometry &geometry, Vec2 from, Vec2 to,
                        const RouteOptions &opt)
{
    TaxiRoute route;
    route.aircraftClass = opt.aircraftClass;
    Graph graph;
    if (!buildGraph(airport, geometry, from, to, opt, graph, route)) {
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
    // Split points (joins, crossings, start / end) connected along their segments;
    // also covers start and end on one segment
    linkSplits(graph);

    // Dijkstra; with `limit` taxiways narrower than that class are closed
    const auto n = graph.nodes.size();
    std::vector<double> dist;
    std::vector<int> prev;
    std::vector<const Edge *> via; // edge used to reach each node
    auto search = [&](char limit) {
        dist.assign(n, std::numeric_limits<double>::infinity());
        prev.assign(n, -1);
        via.assign(n, nullptr);
        using Item = std::pair<double, int>;
        std::priority_queue<Item, std::vector<Item>, std::greater<>> queue;
        dist[static_cast<std::size_t>(start)] = 0.0;
        queue.push({0.0, start});
        while (!queue.empty()) {
            const auto [d, u] = queue.top();
            queue.pop();
            if (d > dist[static_cast<std::size_t>(u)]) {
                continue;
            }
            if (u == end) {
                return true;
            }
            for (const Edge &e : graph.adj[static_cast<std::size_t>(u)]) {
                if (limit && e.width && e.width < limit) {
                    continue; // too narrow for the aircraft
                }
                const double nd = d + e.cost;
                if (nd < dist[static_cast<std::size_t>(e.to)]) {
                    dist[static_cast<std::size_t>(e.to)] = nd;
                    prev[static_cast<std::size_t>(e.to)] = u;
                    via[static_cast<std::size_t>(e.to)] = &e;
                    queue.push({nd, e.to});
                }
            }
        }
        return std::isfinite(dist[static_cast<std::size_t>(end)]);
    };
    const char limit = route.source == TaxiRoute::Source::Network ? opt.aircraftClass : 0;
    route.sizeChecked = true;
    if (!search(limit)) {
        if (!limit || !search(0)) {
            route.error = "No connection along the taxiways to the destination.";
            return route;
        }
        route.sizeChecked = false; // only possible over taxiways too narrow for the aircraft
    }
    if (route.source == TaxiRoute::Source::Lines) {
        route.sizeChecked = opt.aircraftClass == 0; // the lines carry no width classes
    }

    std::vector<int> path;
    std::vector<const Edge *> edges;
    for (int v = end; v >= 0; v = prev[static_cast<std::size_t>(v)]) {
        path.push_back(v);
        edges.push_back(via[static_cast<std::size_t>(v)]);
    }
    std::reverse(path.begin(), path.end());
    std::reverse(edges.begin(), edges.end());
    fillPath(graph, path, edges, opt, route);
    route.ok = true;
    return route;
}

TaxiRoute planTaxiRouteTo(const aptdat::Airport &airport, const MapGeometry &geometry, Vec2 from,
                          const Destination &to, const RouteOptions &opt)
{
    if (!to.valid(geometry)) {
        TaxiRoute route;
        route.error = "No destination.";
        return route;
    }
    TaxiRoute route = planTaxiRoute(airport, geometry, from, to.position(geometry), opt);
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
    if (!buildGraph(airport, geometry, from, hasDest ? spec.destination.position(geometry) : from, opt, graph, route)) {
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
    }
    linkSplits(graph);

    // Search over (node, stage). Per taxiway k (0-based) three stages:
    // 3k on the way to it (other taxiways allowed: gaps between the entered
    // ones are filled), 3k + 1 joined, 3k + 2 taxied along it (only then may
    // the way to the next one begin, so a taxiway is not "used" at the very
    // node it was joined - one-way edges against the way entered give no
    // route along it). 3L: to the destination. Joining is a free step at a
    // node where the taxiway leaves.
    const int L = static_cast<int>(spec.taxiways.size());
    const int P = 3 * L + 1;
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
        if (e.name < 0) {
            return e.cost;
        }
        if (stage == 3 * L) { // to the destination: along the last taxiway, others cost more
            return matches[static_cast<std::size_t>(L - 1)][static_cast<std::size_t>(e.name)] ? e.cost
                                                                                              : e.cost * opt.offListCostFactor;
        }
        // On the way to taxiway k: not along it yet (that is stage 3k + 1 / 2;
        // equal cost here would leave it joined where it was only reached,
        // unable to move on), other taxiways cost more
        return matches[static_cast<std::size_t>(k)][static_cast<std::size_t>(e.name)] ? kClosed
                                                                                      : e.cost * opt.offListCostFactor;
    };

    const std::size_t states = graph.nodes.size() * static_cast<std::size_t>(P);
    std::vector<double> dist(states, kClosed);
    std::vector<int> prev(states, -1);
    std::vector<const Edge *> via(states, nullptr);
    using Item = std::pair<double, int>;
    std::priority_queue<Item, std::vector<Item>, std::greater<>> queue;
    const int startState = start * P;
    dist[static_cast<std::size_t>(startState)] = 0.0;
    queue.push({0.0, startState});
    int target = -1, maxStage = 0;
    auto relax = [&](int fromState, int toState, double d, const Edge *e) {
        if (d < dist[static_cast<std::size_t>(toState)]) {
            dist[static_cast<std::size_t>(toState)] = d;
            prev[static_cast<std::size_t>(toState)] = fromState;
            via[static_cast<std::size_t>(toState)] = e;
            queue.push({d, toState});
        }
    };
    while (!queue.empty()) {
        const auto [d, s] = queue.top();
        queue.pop();
        if (d > dist[static_cast<std::size_t>(s)]) {
            continue;
        }
        const int u = s / P, stage = s % P;
        maxStage = std::max(maxStage, stage);
        if (hasDest ? (u == end && stage == 3 * L) : stage == 3 * L - 2) {
            target = s;
            break;
        }
        // Join taxiway k where it leaves; after taxiing along it, on to the next one (or the destination)
        if (stage < 3 * L && stage % 3 == 0) {
            if (onTaxiway(u, stage / 3)) {
                relax(s, s + 1, d, nullptr);
            }
        } else if (stage % 3 == 2 && (stage + 1 < 3 * L || hasDest)) {
            relax(s, s + 1, d, nullptr);
        }
        for (const Edge &e : graph.adj[static_cast<std::size_t>(u)]) {
            int next;
            const double c = cost(e, stage, next);
            if (c < kClosed) {
                relax(s, e.to * P + next, d + c, &e);
            }
        }
    }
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
    for (int s = target; s >= 0; s = prev[static_cast<std::size_t>(s)]) {
        path.push_back(s / P);
        edges.push_back(via[static_cast<std::size_t>(s)]);
    }
    std::reverse(path.begin(), path.end());
    std::reverse(edges.begin(), edges.end());
    fillPath(graph, path, edges, opt, route);
    route.ok = true;
    route.sizeChecked = route.narrowTaxiways.empty();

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
