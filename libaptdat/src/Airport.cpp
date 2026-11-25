#include "aptdat/Airport.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace aptdat {

std::string Airport::icaoCode() const
{
    auto it = metadata.find("icao_code");
    return it == metadata.end() ? std::string() : it->second;
}

namespace {

constexpr double kEarthRadiusM = 6371008.8;
constexpr int    kMaxStepsPerCurve = 64;

// Approximate distance for short distances (equirectangular).
double distanceM(const LatLon &a, const LatLon &b)
{
    constexpr double deg = std::numbers::pi / 180.0;
    const double x = (b.lon - a.lon) * deg * std::cos((a.lat + b.lat) * 0.5 * deg);
    const double y = (b.lat - a.lat) * deg;
    return std::sqrt(x * x + y * y) * kEarthRadiusM;
}

LatLon mirror(const LatLon &pos, const LatLon &control)
{
    return {2.0 * pos.lat - control.lat, 2.0 * pos.lon - control.lon};
}

LatLon lerp(const LatLon &a, const LatLon &b, double t)
{
    return {a.lat + (b.lat - a.lat) * t, a.lon + (b.lon - a.lon) * t};
}

// Appends points of the curve p0..p3 for t in (0, 1]; p0 itself is not added.
void appendCubic(std::vector<LatLon> &out, const LatLon &p0, const LatLon &p1, const LatLon &p2,
                 const LatLon &p3, double maxSegmentM)
{
    // Control polygon length >= curve length: a safe upper bound for step count.
    const double len = distanceM(p0, p1) + distanceM(p1, p2) + distanceM(p2, p3);
    const int steps = std::clamp(static_cast<int>(std::ceil(len / maxSegmentM)), 1, kMaxStepsPerCurve);
    for (int k = 1; k <= steps; ++k) {
        const double t = static_cast<double>(k) / steps;
        // de Casteljau
        const LatLon a = lerp(p0, p1, t), b = lerp(p1, p2, t), c = lerp(p2, p3, t);
        const LatLon d = lerp(a, b, t), e = lerp(b, c, t);
        out.push_back(k == steps ? p3 : lerp(d, e, t));
    }
}

} // namespace

std::vector<LatLon> tessellate(const Path &path, double maxSegmentM)
{
    std::vector<LatLon> out;
    const std::size_t n = path.nodes.size();
    if (n == 0) {
        return out;
    }
    if (!(maxSegmentM > 0.0)) {
        maxSegmentM = 5.0;
    }

    out.push_back(path.nodes[0].pos);
    const std::size_t segments = path.closed ? n : n - 1;
    for (std::size_t i = 0; i < segments; ++i) {
        const PathNode &a = path.nodes[i];
        const PathNode &b = path.nodes[(i + 1) % n];

        if (!a.control && !b.control) {
            out.push_back(b.pos);
            continue;
        }
        // Outgoing control of a, incoming (mirrored) control of b. With only
        // one of them the curve is quadratic, expressed here as a cubic.
        LatLon c1, c2;
        if (a.control && b.control) {
            c1 = *a.control;
            c2 = mirror(b.pos, *b.control);
        } else {
            const LatLon q = a.control ? *a.control : mirror(b.pos, *b.control);
            c1 = lerp(a.pos, q, 2.0 / 3.0);
            c2 = lerp(b.pos, q, 2.0 / 3.0);
        }
        appendCubic(out, a.pos, c1, c2, b.pos, maxSegmentM);
    }

    if (path.closed && out.size() > 1) {
        out.pop_back(); // the closing segment ended on the first point again
    }
    return out;
}

} // namespace aptdat
