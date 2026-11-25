#include "aptdat/AirportIndex.h"
#include "aptdat/AptDatParser.h"

#include "TestUtil.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using aptnav::test::TempRoot;
using Catch::Approx;
using namespace aptdat;

namespace {

// Fictional airport exercising every parsed row type.
const char *kAirport =
    "I\n"
    "1200 Version - test data\n"
    "\n"
    "1   1500 0 0 XTST Test  Field\n"
    "1302 city Testville\n"
    "1302 icao_code XTST\n"
    "1302 datum_lat 47.5\n"
    "1302 datum_lon 11.25\n"
    "1302 empty_value\n"
    "100 45.00 2 1 0.25 1 2 1 09L 47.40 11.10 120.5 60.0 3 7 1 2 27R 47.40 11.30 0.0 0.0 3 0 0 0\n"
    "101 30.00 1 04 49.0 13.0 22 49.2 13.2\n"
    "102 H1 50.5 14.5 90.0 12.00 15.00 1 1 0 0.25 0\n"
    "102 H2 50.6 14.6 0.0 10.00 10.00\n"
    "100 broken row\n"
    "110 1 0.25 315.4 Main Apron\n"
    "111 47.000 11.000\n"
    "112 47.000 11.010 47.001 11.010\n"
    "111 47.010 11.010 1 102\n"
    "113 47.010 11.000\n"
    "111 47.004 11.004\n"
    "111 47.004 11.006\n"
    "113 47.006 11.005\n"
    "120 Taxiway A centreline\n"
    "111 47.1 11.1 1\n"
    "116 47.2 11.2 47.25 11.25 1 101\n"
    "120\n"
    "111 47.3 11.3 51\n"
    "114 47.4 11.4 47.45 11.45\n"
    "130 Airport boundary\n"
    "111 46.9 10.9\n"
    "111 46.9 11.4\n"
    "113 47.6 11.4\n"
    "111 0.0 0.0\n"
    "110 2 0.25 0.0\n"
    "111 47.0 11.0\n"
    "111 47.0 11.1\n"
    "1201 47.40 11.10 both 0 rwy hold\n"
    "1201 47.41 11.10 dest 1\n"
    "1201 47.42 11.10 init 2\n"
    "1201 47.43 11.10 junc 3\n"
    "1202 0 1 twoway taxiway_C A\n"
    "1204 departure 09L,27R\n"
    "1204 ils 27R\n"
    "1202 1 2 oneway runway 09L/27R\n"
    "1202 2 3 twoway taxiway\n"
    "1204 bogus 09L\n"
    "1300 47.45 11.15 -136.6 gate jets|heavy Gate A1\n"
    "1301 E airline dlh  lh  \n"
    "1300 47.46 11.16 90.0 tie_down props GA Parking\n"
    "1300 47.47 11.17 0.0 hangar all\n"
    "1300 47.48 11.18 0.0 misc helos\n"
    "1301 B cargo\n"
    "15 47.49 11.19 180.0 Old Ramp 3\n"
    "1301 A general_aviation\n"
    "20 47.40 11.12 89.9 0 2 {@Y}A{@L}B\n"
    "1050 118275 ATIS\n"
    "1051 122805 CTAF\n"
    "1052 121905 DEL\n"
    "1053 121755 Ground\n"
    "1054 118705 Tower\n"
    "1055 120805 Approach\n"
    "1056 125355 Departure\n"
    "54 11870 Tower (legacy 25 kHz)\n"
    "1400 47.0 11.0 0 baggage_train 3 Truck\n"
    "\n"
    "1   10 0 0 XNXT Next Airport\n"
    "100 30.00 1 0 0.25 0 0 0 18 0.0 0.0 0 0 1 0 0 0 36 0.1 0.0 0 0 1 0 0 0\n"
    "99\n";

} // namespace

TEST_CASE("apt.dat version header", "[parser]")
{
    CHECK(parseVersionHeader("1200 Version - data cycle 2401") == 1200);
    CHECK(parseVersionHeader("1100 Version - X-Plane 11") == 1100);
    CHECK(parseVersionHeader("1    1234 0 0 EDDM Muenchen") == 0);
    CHECK(parseVersionHeader("") == 0);
}

TEST_CASE("parser: header, metadata, reference", "[parser]")
{
    const auto apt = parseAirportText(kAirport);
    REQUIRE(apt);
    CHECK(apt->ident == "XTST");
    CHECK(apt->name == "Test  Field");
    CHECK(apt->rowCode == 1);
    CHECK(apt->elevationFt == Approx(1500));
    CHECK(apt->icaoCode() == "XTST");
    CHECK(apt->metadata.at("city") == "Testville");
    CHECK(apt->metadata.at("empty_value").empty());
    REQUIRE(apt->hasReference);
    CHECK(apt->reference.lat == Approx(47.5));
    CHECK(apt->reference.lon == Approx(11.25));
}

TEST_CASE("parser: runways, waterways, helipads", "[parser]")
{
    const auto apt = parseAirportText(kAirport);
    REQUIRE(apt);
    REQUIRE(apt->runways.size() == 2);   // broken 100 row skipped

    const auto &r = apt->runways[0];
    CHECK(r.type == RunwayType::Land);
    CHECK(r.widthM == Approx(45));
    CHECK(r.surface == 2);
    CHECK(r.shoulder == 1);
    CHECK(r.centreLights);
    CHECK(r.edgeLights == 2);
    CHECK(r.distanceSigns);
    CHECK(r.ends[0].name == "09L");
    CHECK(r.ends[0].threshold == LatLon{47.40, 11.10});
    CHECK(r.ends[0].displacedM == Approx(120.5));
    CHECK(r.ends[0].overrunM == Approx(60));
    CHECK(r.ends[0].markings == 3);
    CHECK(r.ends[0].approachLights == 7);
    CHECK(r.ends[0].tdzLights);
    CHECK(r.ends[0].reil == 2);
    CHECK(r.ends[1].name == "27R");
    CHECK_FALSE(r.ends[1].tdzLights);

    const auto &w = apt->runways[1];
    CHECK(w.type == RunwayType::Water);
    CHECK(w.buoys);
    CHECK(w.ends[0].name == "04");
    CHECK(w.ends[1].threshold == LatLon{49.2, 13.2});

    REQUIRE(apt->helipads.size() == 2);
    CHECK(apt->helipads[0].name == "H1");
    CHECK(apt->helipads[0].centre == LatLon{50.5, 14.5});
    CHECK(apt->helipads[0].headingDeg == Approx(90));
    CHECK(apt->helipads[0].lengthM == Approx(12));
    CHECK(apt->helipads[0].widthM == Approx(15));
    CHECK(apt->helipads[0].surface == 1);
    CHECK(apt->helipads[1].name == "H2");   // short row: optional fields defaulted
    CHECK(apt->helipads[1].surface == 0);
}

TEST_CASE("parser: pavements with holes, bezier nodes and attributes", "[parser]")
{
    const auto apt = parseAirportText(kAirport);
    REQUIRE(apt);
    REQUIRE(apt->pavements.size() == 2);

    const auto &p = apt->pavements[0];
    CHECK(p.name == "Main Apron");
    CHECK(p.surface == 1);
    CHECK(p.textureHeadingDeg == Approx(315.4));
    REQUIRE(p.rings.size() == 2);   // outer + hole
    CHECK(p.rings[0].closed);
    REQUIRE(p.rings[0].nodes.size() == 4);
    CHECK_FALSE(p.rings[0].nodes[0].control);
    REQUIRE(p.rings[0].nodes[1].control);
    CHECK(*p.rings[0].nodes[1].control == LatLon{47.001, 11.010});
    CHECK(p.rings[0].nodes[2].lineType == 1);
    CHECK(p.rings[0].nodes[2].lightType == 102);
    CHECK(p.rings[1].nodes.size() == 3);

    // Second pavement is cut off by the 1201 row: kept as an open ring
    const auto &p2 = apt->pavements[1];
    CHECK(p2.name.empty());
    REQUIRE(p2.rings.size() == 1);
    CHECK_FALSE(p2.rings[0].closed);
    CHECK(p2.rings[0].nodes.size() == 2);
}

TEST_CASE("parser: linear features and boundaries", "[parser]")
{
    const auto apt = parseAirportText(kAirport);
    REQUIRE(apt);
    REQUIRE(apt->linearFeatures.size() == 2);

    const auto &l = apt->linearFeatures[0];
    CHECK(l.name == "Taxiway A centreline");
    REQUIRE(l.paths.size() == 1);
    CHECK_FALSE(l.paths[0].closed);   // ended by 116
    REQUIRE(l.paths[0].nodes.size() == 2);
    CHECK(l.paths[0].nodes[0].lineType == 1);
    CHECK(l.paths[0].nodes[1].lightType == 101);
    REQUIRE(l.paths[0].nodes[1].control);

    CHECK(apt->linearFeatures[1].name.empty());
    REQUIRE(apt->linearFeatures[1].paths.size() == 1);
    CHECK(apt->linearFeatures[1].paths[0].closed);   // ended by 114
    CHECK(apt->linearFeatures[1].paths[0].nodes[0].lineType == 51);

    REQUIRE(apt->boundaries.size() == 1);
    CHECK(apt->boundaries[0].name == "Airport boundary");
    REQUIRE(apt->boundaries[0].rings.size() == 1);   // stray single 111 after 113 is dropped
    CHECK(apt->boundaries[0].rings[0].nodes.size() == 3);
}

TEST_CASE("parser: taxi network", "[parser]")
{
    const auto apt = parseAirportText(kAirport);
    REQUIRE(apt);
    REQUIRE(apt->taxiNodes.size() == 4);
    CHECK(apt->taxiNodes[0].id == 0);
    CHECK(apt->taxiNodes[0].usage == TaxiNodeUsage::Both);
    CHECK(apt->taxiNodes[0].name == "rwy hold");
    CHECK(apt->taxiNodes[1].usage == TaxiNodeUsage::Dest);
    CHECK(apt->taxiNodes[1].name.empty());
    CHECK(apt->taxiNodes[2].usage == TaxiNodeUsage::Init);
    CHECK(apt->taxiNodes[3].usage == TaxiNodeUsage::Junction);

    REQUIRE(apt->taxiEdges.size() == 3);
    const auto &e0 = apt->taxiEdges[0];
    CHECK(e0.from == 0);
    CHECK(e0.to == 1);
    CHECK_FALSE(e0.oneWay);
    CHECK_FALSE(e0.isRunway);
    CHECK(e0.widthClass == 'C');
    CHECK(e0.name == "A");
    REQUIRE(e0.activeZones.size() == 2);
    CHECK(e0.activeZones[0].kind == ActiveZoneKind::Departure);
    CHECK(e0.activeZones[0].runways == std::vector<std::string>{"09L", "27R"});
    CHECK(e0.activeZones[1].kind == ActiveZoneKind::Ils);

    CHECK(apt->taxiEdges[1].oneWay);
    CHECK(apt->taxiEdges[1].isRunway);
    CHECK(apt->taxiEdges[1].name == "09L/27R");

    CHECK(apt->taxiEdges[2].widthClass == 0);   // plain "taxiway"
    CHECK(apt->taxiEdges[2].name.empty());
    CHECK(apt->taxiEdges[2].activeZones.empty()); // unknown zone kind ignored
}

TEST_CASE("parser: startup locations", "[parser]")
{
    const auto apt = parseAirportText(kAirport);
    REQUIRE(apt);
    const auto &s = apt->startupLocations;
    REQUIRE(s.size() == 5);

    CHECK(s[0].type == StartupType::Gate);
    CHECK(s[0].headingDeg == Approx(-136.6));
    CHECK(s[0].aircraftTypes == "jets|heavy");
    CHECK(s[0].name == "Gate A1");
    CHECK(s[0].widthClass == 'E');
    CHECK(s[0].operationType == "airline");
    CHECK(s[0].airlines == std::vector<std::string>{"dlh", "lh"});

    CHECK(s[1].type == StartupType::TieDown);
    CHECK(s[1].widthClass == 0);          // no 1301
    CHECK(s[2].type == StartupType::Hangar);
    CHECK(s[2].name.empty());
    CHECK(s[3].type == StartupType::Misc);
    CHECK(s[3].widthClass == 'B');
    CHECK(s[3].operationType == "cargo");
    CHECK(s[3].airlines.empty());

    CHECK(s[4].name == "Old Ramp 3");     // legacy row 15
    CHECK(s[4].aircraftTypes.empty());
    CHECK(s[4].widthClass == 0);          // 1301 after row 15 is ignored
}

TEST_CASE("parser: frequencies and signs", "[parser]")
{
    const auto apt = parseAirportText(kAirport);
    REQUIRE(apt);
    const auto &f = apt->frequencies;
    REQUIRE(f.size() == 8);
    CHECK(f[0].type == FrequencyType::Atis);
    CHECK(f[0].kHz == 118275);
    CHECK(f[0].name == "ATIS");
    CHECK(f[1].type == FrequencyType::Unicom);
    CHECK(f[2].type == FrequencyType::Delivery);
    CHECK(f[3].type == FrequencyType::Ground);
    CHECK(f[4].type == FrequencyType::Tower);
    CHECK(f[5].type == FrequencyType::Approach);
    CHECK(f[6].type == FrequencyType::Departure);
    CHECK(f[7].type == FrequencyType::Tower);
    CHECK(f[7].kHz == 118700);            // legacy units of 10 kHz
    CHECK(f[7].name == "Tower (legacy 25 kHz)");

    REQUIRE(apt->signs.size() == 1);
    CHECK(apt->signs[0].text == "{@Y}A{@L}B");
    CHECK(apt->signs[0].size == 2);
    CHECK(apt->signs[0].headingDeg == Approx(89.9));
}

TEST_CASE("parser: stops at the next airport", "[parser]")
{
    const auto apt = parseAirportText(kAirport);
    REQUIRE(apt);
    for (const auto &r : apt->runways) {
        CHECK(r.ends[0].name != "18");
    }
}

TEST_CASE("parser: reference falls back to the first runway or helipad", "[parser]")
{
    const auto a = parseAirportText(
        "17 0 0 0 XHEL Heli\n"
        "102 H1 50.5 14.5 0 10 10\n"
        "100 30 1 0 0.25 0 0 0 18 48.0 12.0 0 0 1 0 0 0 36 47.9 12.0 0 0 1 0 0 0\n");
    REQUIRE(a);
    REQUIRE(a->hasReference);
    CHECK(a->reference == LatLon{50.5, 14.5});   // first in file order

    const auto b = parseAirportText("1 0 0 0 XNOP Nothing\n1302 datum_lat 47.0\n");
    REQUIRE(b);
    CHECK_FALSE(b->hasReference);                // datum_lon missing, no runways

    CHECK_FALSE(parseAirportText("I\n1200 Version\n99\n"));
    CHECK_FALSE(parseAirportText("1 0 0 0\n"));   // header without ident
}

TEST_CASE("parseAirport reads from a file at the index offset", "[parser]")
{
    TempRoot root;
    const auto file = root.write("Global Scenery/Global Airports/Earth nav data/apt.dat", kAirport);

    AirportIndex index;
    REQUIRE(index.build(readSceneryPacks(root.path)));

    const auto loc = index.locate("XNXT");
    REQUIRE(loc);
    const auto next = parseAirport(loc->aptDat, loc->offset);
    REQUIRE(next);
    CHECK(next->ident == "XNXT");
    REQUIRE(next->runways.size() == 1);
    CHECK(next->runways[0].ends[0].name == "18");

    const auto tst = parseAirport(file, index.find("XTST")->offset);
    REQUIRE(tst);
    CHECK(tst->startupLocations.size() == 5);
    CHECK(tst->taxiEdges.size() == 3);

    CHECK_FALSE(parseAirport(file, 0));                  // "I" is not an airport header
    CHECK_FALSE(parseAirport(file, 1u << 30));           // past the end
    CHECK_FALSE(parseAirport(root.path / "missing.dat", 0));
}
