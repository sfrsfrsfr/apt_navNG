#include "aptdat/Airport.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>

using namespace aptdat;
using Catch::Approx;

namespace {

PathNode node(double lat, double lon)
{
    return PathNode{{lat, lon}, std::nullopt, 0, 0};
}

PathNode curve(double lat, double lon, double cLat, double cLon)
{
    return PathNode{{lat, lon}, LatLon{cLat, cLon}, 0, 0};
}

double metres(const LatLon &a, const LatLon &b)
{
    const double deg = 3.14159265358979323846 / 180.0;
    const double x = (b.lon - a.lon) * deg * std::cos((a.lat + b.lat) * 0.5 * deg);
    const double y = (b.lat - a.lat) * deg;
    return std::sqrt(x * x + y * y) * 6371008.8;
}

} // namespace

TEST_CASE("tessellate: straight paths are unchanged", "[geometry]")
{
    Path open{{node(0, 0), node(0, 1), node(1, 1)}, false};
    CHECK(tessellate(open) == std::vector<LatLon>{{0, 0}, {0, 1}, {1, 1}});

    Path ring{{node(0, 0), node(0, 1), node(1, 1)}, true};
    CHECK(tessellate(ring) == std::vector<LatLon>{{0, 0}, {0, 1}, {1, 1}});   // no repeated first point

    CHECK(tessellate(Path{}).empty());
    CHECK(tessellate(Path{{node(5, 5)}, false}) == std::vector<LatLon>{{5, 5}});
}

TEST_CASE("tessellate: cubic segment with mirrored incoming control", "[geometry]")
{
    // ~111 m east-west segment near the equator. A's control is north of A;
    // B's control is south of B, so its mirror (incoming control) is north of B:
    // a symmetric arc bulging north.
    const double d = 0.001;
    Path p{{curve(0, 0, d, 0), curve(0, d, -d, d)}, false};
    const auto pts = tessellate(p, 5.0);

    REQUIRE(pts.size() > 10);
    CHECK(pts.front() == LatLon{0, 0});
    CHECK(pts.back() == LatLon{0, d});
    // Symmetric arc bulging north: max latitude 0.75*d at t = 0.5
    double maxLat = 0;
    for (const auto &q : pts) {
        maxLat = std::max(maxLat, q.lat);
    }
    CHECK(maxLat == Approx(0.75 * d).epsilon(0.01));
    for (std::size_t i = 1; i < pts.size(); ++i) {
        CHECK(metres(pts[i - 1], pts[i]) <= 1.5 * 5.0);   // "about" maxSegmentM
    }
}

TEST_CASE("tessellate: quadratic when only one node has a control point", "[geometry]")
{
    const double d = 0.001;
    // Only A has a control (north of midpoint): quadratic, apex 0.5*d at t = 0.5
    Path a{{curve(0, 0, d, d / 2), node(0, d)}, false};
    // Only B has a control: its mirror 2*B - control = (d, d/2) must give the same curve
    Path b{{node(0, 0), curve(0, d, -d, 1.5 * d)}, false};

    const auto pa = tessellate(a, 2.0);
    const auto pb = tessellate(b, 2.0);
    REQUIRE(pa.size() == pb.size());
    for (std::size_t i = 0; i < pa.size(); ++i) {
        CHECK(pa[i].lat == Approx(pb[i].lat).margin(1e-12));
        CHECK(pa[i].lon == Approx(pb[i].lon).margin(1e-12));
    }
    double maxLat = 0;
    for (const auto &q : pa) {
        maxLat = std::max(maxLat, q.lat);
    }
    CHECK(maxLat == Approx(0.5 * d).epsilon(0.01));
}

TEST_CASE("tessellate: closing segment of a ring is curved too", "[geometry]")
{
    const double d = 0.001;
    Path ring{{node(0, 0), node(0, d), curve(d, d, d, 0)}, true};
    const auto pts = tessellate(ring, 5.0);
    CHECK(pts.size() > 5);                         // curve from the last node back to the first
    CHECK(pts.front() == LatLon{0, 0});
    CHECK_FALSE(pts.back() == LatLon{0, 0});
}

TEST_CASE("tessellate: step count is capped", "[geometry]")
{
    Path p{{curve(0, 0, 1, 0), curve(0, 1, -1, 1)}, false};   // ~100 km curve
    CHECK(tessellate(p, 1.0).size() == 65);                   // 1 + 64 steps max
}
