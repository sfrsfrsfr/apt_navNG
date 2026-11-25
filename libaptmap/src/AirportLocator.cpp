#include "aptmap/AirportLocator.h"

#include "aptmap/Projection.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace aptmap {

namespace {

// Convex hull (Andrew's monotone chain) in a local projection.
std::vector<Vec2> convexHull(std::vector<Vec2> pts)
{
    std::sort(pts.begin(), pts.end(), [](Vec2 a, Vec2 b) { return a.x != b.x ? a.x < b.x : a.y < b.y; });
    pts.erase(std::unique(pts.begin(), pts.end()), pts.end());
    if (pts.size() < 3) {
        return pts;
    }
    auto cross = [](Vec2 o, Vec2 a, Vec2 b) {
        return static_cast<double>(a.x - o.x) * (b.y - o.y) - static_cast<double>(a.y - o.y) * (b.x - o.x);
    };
    std::vector<Vec2> hull(2 * pts.size());
    std::size_t k = 0;
    for (std::size_t i = 0; i < pts.size(); ++i) {
        while (k >= 2 && cross(hull[k - 2], hull[k - 1], pts[i]) <= 0) {
            --k;
        }
        hull[k++] = pts[i];
    }
    for (std::size_t i = pts.size() - 1, t = k + 1; i > 0; --i) {
        while (k >= t && cross(hull[k - 2], hull[k - 1], pts[i - 1]) <= 0) {
            --k;
        }
        hull[k++] = pts[i - 1];
    }
    hull.resize(k - 1);
    return hull;
}

// Distance from the origin to segment a-b.
double originToSegment(Vec2 a, Vec2 b)
{
    const double dx = b.x - a.x, dy = b.y - a.y;
    const double len2 = dx * dx + dy * dy;
    double t = len2 > 0 ? -(a.x * dx + a.y * dy) / len2 : 0.0;
    t = std::clamp(t, 0.0, 1.0);
    const double px = a.x + t * dx, py = a.y + t * dy;
    return std::sqrt(px * px + py * py);
}

// Even-odd rule: is the origin inside the polygon?
bool containsOrigin(const std::vector<Vec2> &poly)
{
    bool inside = false;
    for (std::size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++) {
        const Vec2 a = poly[i], b = poly[j];
        if ((a.y > 0) != (b.y > 0)) {
            const double x = a.x + (0.0 - a.y) * static_cast<double>(b.x - a.x) / static_cast<double>(b.y - a.y);
            if (x > 0) {
                inside = !inside;
            }
        }
    }
    return inside;
}

double referenceDistanceM(const aptdat::LatLon &a, const aptdat::LatLon &b)
{
    return length(LocalProjection(a).toLocal(b));
}

} // namespace

AirportArea computeArea(const aptdat::Airport &apt)
{
    AirportArea area;

    for (const auto &b : apt.boundaries) {
        for (aptdat::Path ring : b.rings) {
            ring.closed = true;
            auto pts = aptdat::tessellate(ring, 20.0);
            if (pts.size() >= 3) {
                area.polygons.push_back(std::move(pts));
            }
        }
    }
    if (!area.polygons.empty()) {
        return area;
    }

    // No boundary: convex hull of everything that has a position
    aptdat::LatLon origin = apt.hasReference ? apt.reference : aptdat::LatLon{};
    std::vector<aptdat::LatLon> geo;
    for (const auto &p : apt.pavements) {
        for (const auto &r : p.rings) {
            for (const auto &n : r.nodes) {
                geo.push_back(n.pos);
            }
        }
    }
    for (const auto &r : apt.runways) {
        geo.push_back(r.ends[0].threshold);
        geo.push_back(r.ends[1].threshold);
    }
    for (const auto &h : apt.helipads) {
        geo.push_back(h.centre);
    }
    for (const auto &n : apt.taxiNodes) {
        geo.push_back(n.pos);
    }
    for (const auto &s : apt.startupLocations) {
        geo.push_back(s.pos);
    }
    if (geo.empty()) {
        if (apt.hasReference) {
            area.polygons.push_back({apt.reference});
        }
        return area;
    }
    if (!apt.hasReference) {
        origin = geo.front();
    }

    const LocalProjection proj(origin);
    std::vector<Vec2> local;
    local.reserve(geo.size());
    for (const auto &p : geo) {
        local.push_back(proj.toLocal(p));
    }
    auto &poly = area.polygons.emplace_back();
    for (Vec2 v : convexHull(std::move(local))) {
        poly.push_back(proj.toGeo(v));
    }
    return area;
}

double distanceToArea(const AirportArea &area, const aptdat::LatLon &p)
{
    const LocalProjection proj(p); // aircraft at the origin
    double best = std::numeric_limits<double>::infinity();
    for (const auto &poly : area.polygons) {
        std::vector<Vec2> local;
        local.reserve(poly.size());
        for (const auto &q : poly) {
            local.push_back(proj.toLocal(q));
        }
        if (local.size() >= 3 && containsOrigin(local)) {
            return 0.0;
        }
        if (local.size() == 1) {
            best = std::min(best, static_cast<double>(length(local[0])));
            continue;
        }
        // Polygon edges (closing edge included); a 2-point "polygon" is one segment
        const std::size_t edges = local.size() >= 3 ? local.size() : local.size() - 1;
        for (std::size_t i = 0; i < edges; ++i) {
            best = std::min(best, originToSegment(local[i], local[(i + 1) % local.size()]));
        }
    }
    return best;
}

AirportLocator::AirportLocator(const aptdat::AirportIndex &index, AreaLoader loader, Config config)
    : index_(index), loader_(std::move(loader)), config_(config)
{
}

AirportLocator::Result AirportLocator::update(const aptdat::LatLon &aircraft)
{
    // Candidates by reference point distance (cheap prefilter over the whole index)
    struct Candidate {
        const aptdat::IndexedAirport *apt;
        double refDistance;
    };
    std::vector<Candidate> candidates;
    const double degLat = config_.searchRadiusM / 111195.0;
    for (const auto &a : index_.airports()) {
        if (!a.hasPosition || std::abs(a.position.lat - aircraft.lat) > degLat) {
            continue;
        }
        const double d = referenceDistanceM(aircraft, a.position);
        if (d <= config_.searchRadiusM) {
            candidates.push_back({&a, d});
        }
    }
    std::sort(candidates.begin(), candidates.end(),
              [](const Candidate &x, const Candidate &y) { return x.refDistance < y.refDistance; });

    if (cache_.size() > 4000) {
        cache_.clear(); // long flights: don't grow without bound
    }

    struct Evaluated {
        const aptdat::IndexedAirport *apt;
        double refDistance;
        double areaDistance;
    };
    std::vector<Evaluated> evaluated;
    bool pending = false;
    int loads = 0;
    for (const auto &c : candidates) {
        auto it = cache_.find(c.apt->ident);
        if (it == cache_.end()) {
            if (loads >= config_.maxLoadsPerUpdate) {
                pending = true;
                continue;
            }
            ++loads;
            it = cache_.emplace(c.apt->ident, loader_(*c.apt)).first;
        }
        if (it->second && !it->second->polygons.empty()) {
            evaluated.push_back({c.apt, c.refDistance, distanceToArea(*it->second, aircraft)});
        }
    }

    Result r;
    // 1. Keep the current airport while the aircraft is inside it
    if (current_.airport) {
        for (const auto &e : evaluated) {
            if (e.apt == current_.airport && e.areaDistance == 0.0) {
                r = {e.apt, 0.0, true, pending};
                current_ = r;
                return r;
            }
        }
    }
    // 2. Any airport containing the aircraft (closest reference point wins)
    for (const auto &e : evaluated) { // sorted by reference distance
        if (e.areaDistance == 0.0) {
            r = {e.apt, 0.0, true, pending};
            current_ = r;
            return r;
        }
    }
    // Unloaded candidates might still contain the aircraft: decide later
    if (pending) {
        current_.pending = true;
        return current_;
    }
    // 3. Nearest area within range
    const Evaluated *best = nullptr;
    for (const auto &e : evaluated) {
        if (e.areaDistance <= config_.maxDistanceM && (!best || e.areaDistance < best->areaDistance)) {
            best = &e;
        }
    }
    if (best) {
        r = {best->apt, best->areaDistance, false, false};
    }
    current_ = r;
    return r;
}

} // namespace aptmap
