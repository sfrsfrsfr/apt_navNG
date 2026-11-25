#include "aptmap/AirportLocator.h"

#include "aptdat/AptDatParser.h"

#include "TestUtil.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstdio>
#include <map>
#include <string>

using namespace aptmap;
using aptdat::LatLon;
using Catch::Approx;

namespace {

constexpr double kM = 1.0 / 111195.08; // 1 m in degrees of latitude (and longitude at the equator)

LatLon east(double metres)
{
    return {0.0, metres * kM};
}

// Square area of side `size` metres with its south-west corner at x0 metres east of 0/0.
AirportArea square(double x0, double size)
{
    return {{{LatLon{0, x0 * kM}, LatLon{0, (x0 + size) * kM}, LatLon{size * kM, (x0 + size) * kM},
              LatLon{size * kM, x0 * kM}}}};
}

// Builds an index with airports at the given positions (lat 0, metres east)
struct Fixture {
    aptnav::test::TempRoot root;
    aptdat::AirportIndex   index;
    std::map<std::string, AirportArea> areas;
    int loads = 0;

    void build(const std::map<std::string, double> &referenceEastM)
    {
        std::string text = "I\n1200 Version\n\n";
        for (const auto &[ident, x] : referenceEastM) {
            char row[256];
            std::snprintf(row, sizeof row, "1 0 0 0 %s Test\n1302 datum_lat 0\n1302 datum_lon %.9f\n", ident.c_str(),
                          x * kM);
            text += row;
        }
        text += "99\n";
        root.write("Global Scenery/Global Airports/Earth nav data/apt.dat", text);
        REQUIRE(index.build(aptdat::readSceneryPacks(root.path)));
    }

    AirportLocator locator(AirportLocator::Config config = {})
    {
        return AirportLocator(
            index,
            [this](const aptdat::IndexedAirport &e) -> std::optional<AirportArea> {
                ++loads;
                auto it = areas.find(e.ident);
                return it == areas.end() ? std::nullopt : std::optional<AirportArea>(it->second);
            },
            config);
    }
};

} // namespace

TEST_CASE("locator: distanceToArea", "[locator]")
{
    const AirportArea a = square(0, 100);
    CHECK(distanceToArea(a, LatLon{50 * kM, 50 * kM}) == 0.0);       // inside
    CHECK(distanceToArea(a, LatLon{50 * kM, 150 * kM}) == Approx(50).epsilon(0.01));  // east of it
    CHECK(distanceToArea(a, LatLon{-30 * kM, -40 * kM}) == Approx(50).epsilon(0.01)); // corner: 3-4-5
}

TEST_CASE("locator: inside, nearest within 1 NM, none beyond", "[locator]")
{
    Fixture f;
    f.build({{"XAAA", 500}, {"XBBB", 5000}});
    f.areas["XAAA"] = square(0, 1000);
    f.areas["XBBB"] = square(4500, 1000);
    auto loc = f.locator({15000, 1852, 10});

    auto r = loc.update(east(300) /* inside XAAA (lat 0 is on its south edge) */);
    REQUIRE(r.airport);
    CHECK(r.airport->ident == "XAAA");
    CHECK(r.inside);

    r = loc.update(east(2500)); // 1500 m east of XAAA, 2000 m west of XBBB
    REQUIRE(r.airport);
    CHECK(r.airport->ident == "XAAA");
    CHECK_FALSE(r.inside);
    CHECK(r.distanceM == Approx(1500).epsilon(0.01));

    r = loc.update(east(3200)); // 2200 m from XAAA, 1300 m from XBBB
    REQUIRE(r.airport);
    CHECK(r.airport->ident == "XBBB");

    r = loc.update({0.5, 0.0}); // ~55 km away from both
    CHECK(r.airport == nullptr);
    CHECK_FALSE(r.pending);
}

TEST_CASE("locator: overlapping areas keep the current airport", "[locator]")
{
    Fixture f;
    f.build({{"XONE", 400}, {"XTWO", 900}});
    f.areas["XONE"] = square(0, 1000);
    f.areas["XTWO"] = square(500, 1000);   // overlaps XONE between 500 and 1000 m
    auto loc = f.locator({15000, 1852, 10});

    auto r = loc.update(east(200));
    CHECK(r.airport->ident == "XONE");
    r = loc.update(east(800));            // in both; reference of XTWO is closer, but XONE is current
    CHECK(r.airport->ident == "XONE");
    r = loc.update(east(1200));           // only XTWO
    CHECK(r.airport->ident == "XTWO");
    r = loc.update(east(800));            // in both again: XTWO is current now
    CHECK(r.airport->ident == "XTWO");
}

TEST_CASE("locator: area loads are limited and cached", "[locator]")
{
    Fixture f;
    f.build({{"XA01", 100}, {"XA02", 200}, {"XA03", 300}, {"XA04", 400}, {"XA05", 500}});
    for (const auto *id : {"XA01", "XA02", "XA03", "XA04", "XA05"}) {
        f.areas[id] = square(10000, 10); // all far away from the aircraft
    }
    auto loc = f.locator({15000, 1852, 2});

    auto r = loc.update(east(0));
    CHECK(r.pending);
    CHECK(f.loads == 2);
    r = loc.update(east(0));
    CHECK(r.pending);
    CHECK(f.loads == 4);
    r = loc.update(east(0));
    CHECK_FALSE(r.pending);
    CHECK(f.loads == 5);
    CHECK(r.airport == nullptr);  // every area is ~10 km away

    loc.update(east(0));
    CHECK(f.loads == 5);          // cached
}

TEST_CASE("locator: airports without area are skipped", "[locator]")
{
    Fixture f;
    f.build({{"XNOA", 100}, {"XYES", 300}});
    f.areas["XYES"] = square(0, 1000);   // XNOA: loader returns nullopt
    auto loc = f.locator({15000, 1852, 10});
    const auto r = loc.update(east(150));
    REQUIRE(r.airport);
    CHECK(r.airport->ident == "XYES");
}

TEST_CASE("computeArea: boundary wins, else convex hull", "[locator]")
{
    char text[1024];
    std::snprintf(text, sizeof text,
                  "1 0 0 0 XHUL Hull\n"
                  "1302 datum_lat 0\n1302 datum_lon 0\n"
                  "100 30 1 0 0.25 0 0 0 09 0 0 0 0 1 0 0 0 27 0 %.9f 0 0 1 0 0 0\n"
                  "1300 %.9f %.9f 0 gate jets G1\n"
                  "1201 %.9f %.9f both 0\n"
                  "99\n",
                  1000 * kM, 200 * kM, 500 * kM, -100 * kM, 500 * kM);
    auto apt = aptdat::parseAirportText(text);
    REQUIRE(apt);
    auto area = computeArea(*apt);
    REQUIRE(area.polygons.size() == 1);
    CHECK(area.polygons[0].size() == 4);  // triangle runway ends + gate + taxi node -> 4 hull points
    CHECK(distanceToArea(area, LatLon{50 * kM, 500 * kM}) == 0.0);
    CHECK(distanceToArea(area, LatLon{300 * kM, 500 * kM}) == Approx(100).epsilon(0.02));

    char withBoundary[512];
    std::snprintf(withBoundary, sizeof withBoundary,
                  "1 0 0 0 XBND Boundary\n"
                  "1302 datum_lat 0\n1302 datum_lon 0\n"
                  "100 30 1 0 0.25 0 0 0 09 0 0 0 0 1 0 0 0 27 0 %.9f 0 0 1 0 0 0\n"
                  "130\n111 0 0\n111 0 %.9f\n111 %.9f %.9f\n113 %.9f 0\n"
                  "99\n",
                  100 * kM, 5000 * kM, 5000 * kM, 5000 * kM, 5000 * kM);
    apt = aptdat::parseAirportText(withBoundary);
    REQUIRE(apt);
    area = computeArea(*apt);
    REQUIRE(area.polygons.size() == 1);
    CHECK(distanceToArea(area, LatLon{4000 * kM, 4000 * kM}) == 0.0);   // inside boundary, far from runway
}
