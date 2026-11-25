#include "aptdat/AirportIndex.h"

#include "TestUtil.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <fstream>
#include <stop_token>
#include <string>

using aptnav::test::TempRoot;
using Catch::Approx;

namespace {

const char *kGlobalAirports = "Global Scenery/Global Airports/Earth nav data/apt.dat";

// Fictional airports (X... idents), hand-written for these tests.
const char *kGlobalAptDat =
    "I\n"
    "1200 Version - test data\n"
    "\n"
    "1      1500 0 0 XAAA Alpha Field\n"
    "1302 icao_code XAAA\n"
    "1302 datum_lat 47.5\n"
    "1302 datum_lon 11.25\n"
    "100 30.00 1 0 0.25 0 0 0 09 47.4 11.1 0 0 1 0 0 0 27 47.4 11.3 0 0 1 0 0 0\n"
    "\n"
    "1        20 0 0 XBBB Bravo  Strip\n"
    "100 20.00 3 0 0.25 0 0 0 18 48.0 12.0 0 0 1 0 0 0 36 47.9 12.0 0 0 1 0 0 0\n"
    "100 20.00 3 0 0.25 0 0 0 09 10.0 10.0 0 0 1 0 0 0 27 10.0 10.2 0 0 1 0 0 0\n"
    "\n"
    "16        0 0 0 XSEA Sea Base\n"
    "101 30.00 0 04 49.0 13.0 22 49.2 13.2\n"
    "\n"
    "17      300 0 0 XHEL Heli Pad\n"
    "102 H1 50.5 14.5 0.0 12.00 12.00 1 0 0 0.25 0\n"
    "\n"
    "1       100 0 0 XNOP No Position\n"
    "1302 city Nowhere\n"
    "\n"
    "99\n";

std::string lineAt(const std::filesystem::path &file, std::uint64_t offset)
{
    std::ifstream in(file, std::ios::binary);
    in.seekg(static_cast<std::streamoff>(offset));
    std::string line;
    std::getline(in, line);
    return line;
}

} // namespace

TEST_CASE("index: airports, names, types and positions", "[index]")
{
    TempRoot root;
    const auto aptDat = root.write(kGlobalAirports, kGlobalAptDat);

    aptdat::AirportIndex index;
    REQUIRE(index.build(aptdat::readSceneryPacks(root.path)));   // no ini -> Global Airports only
    REQUIRE(index.size() == 5);
    REQUIRE(index.files().size() == 1);
    CHECK(index.overridden() == 0);

    const auto *a = index.find("XAAA");
    REQUIRE(a);
    CHECK(a->name == "Alpha Field");
    CHECK(a->icaoCode == "XAAA");
    CHECK(a->rowCode == 1);
    CHECK(a->elevationFt == Approx(1500));
    REQUIRE(a->hasPosition);   // datum wins over runway centre
    CHECK(a->position.lat == Approx(47.5));
    CHECK(a->position.lon == Approx(11.25));
    CHECK(lineAt(aptDat, a->offset) == "1      1500 0 0 XAAA Alpha Field");

    const auto *b = index.find("XBBB");
    REQUIRE(b);
    CHECK(b->name == "Bravo  Strip");   // inner spacing kept
    CHECK(b->icaoCode.empty());
    REQUIRE(b->hasPosition);            // centre of the FIRST runway
    CHECK(b->position.lat == Approx(47.95));
    CHECK(b->position.lon == Approx(12.0));

    const auto *s = index.find("XSEA");
    REQUIRE(s);
    CHECK(s->rowCode == 16);
    CHECK(s->position.lat == Approx(49.1));
    CHECK(s->position.lon == Approx(13.1));

    const auto *h = index.find("XHEL");
    REQUIRE(h);
    CHECK(h->rowCode == 17);
    CHECK(h->position.lat == Approx(50.5));
    CHECK(h->position.lon == Approx(14.5));

    const auto *n = index.find("XNOP");
    REQUIRE(n);
    CHECK_FALSE(n->hasPosition);
    CHECK(lineAt(aptDat, n->offset).starts_with("1       100 0 0 XNOP"));

    CHECK(index.find("ZZZZ") == nullptr);
    CHECK_FALSE(index.locate("ZZZZ"));
}

TEST_CASE("index: lookup is case-insensitive", "[index]")
{
    TempRoot root;
    root.write(kGlobalAirports, kGlobalAptDat);

    aptdat::AirportIndex index;
    REQUIRE(index.build(aptdat::readSceneryPacks(root.path)));
    REQUIRE(index.find("xaaa"));
    CHECK(index.find("xaaa")->ident == "XAAA");

    const auto loc = index.locate("xHeL");
    REQUIRE(loc);
    CHECK(loc->aptDat == index.files()[0]);
    CHECK(loc->offset == index.find("XHEL")->offset);
}

TEST_CASE("index: scenery pack priority, disabled packs, packs without apt.dat", "[index]")
{
    TempRoot root;
    root.write(kGlobalAirports, kGlobalAptDat);
    root.write("Custom Scenery/XAAA_custom/Earth nav data/apt.dat",
               "I\n1200 Version\n\n1 1600 0 0 XAAA Alpha Custom\n99\n");
    root.write("Custom Scenery/XBBB_off/Earth nav data/apt.dat",
               "I\n1200 Version\n\n1 20 0 0 XBBB Bravo Disabled\n99\n");
    std::filesystem::create_directories(root.path / "Custom Scenery" / "mesh_only");

    SECTION("custom above global")
    {
        root.write("Custom Scenery/scenery_packs.ini",
                   "I\n1000 Version\nSCENERY\n\n"
                   "SCENERY_PACK Custom Scenery/mesh_only/\n"
                   "SCENERY_PACK Custom Scenery/XAAA_custom/\n"
                   "SCENERY_PACK_DISABLED Custom Scenery/XBBB_off/\n"
                   "SCENERY_PACK *GLOBAL_AIRPORTS*\n");

        aptdat::AirportIndex index;
        REQUIRE(index.build(aptdat::readSceneryPacks(root.path)));
        CHECK(index.files().size() == 2);   // mesh_only and disabled pack skipped
        CHECK(index.size() == 5);
        CHECK(index.overridden() == 1);
        REQUIRE(index.find("XAAA"));
        CHECK(index.find("XAAA")->name == "Alpha Custom");
        CHECK(index.find("XAAA")->fileIndex == 0);
        CHECK_FALSE(index.find("XAAA")->hasPosition);   // custom entry has no datum/runway
        CHECK(index.find("XBBB")->name == "Bravo  Strip");
    }

    SECTION("global above custom")
    {
        root.write("Custom Scenery/scenery_packs.ini",
                   "I\n1000 Version\nSCENERY\n\n"
                   "SCENERY_PACK *GLOBAL_AIRPORTS*\n"
                   "SCENERY_PACK Custom Scenery/XAAA_custom/\n");

        aptdat::AirportIndex index;
        REQUIRE(index.build(aptdat::readSceneryPacks(root.path)));
        CHECK(index.find("XAAA")->name == "Alpha Field");
        CHECK(index.overridden() == 1);
    }
}

TEST_CASE("index: duplicate ident in the same file keeps the first", "[index]")
{
    TempRoot root;
    root.write(kGlobalAirports,
               "I\n1200 Version\n\n"
               "1 10 0 0 XDUP First\n"
               "1 20 0 0 xdup Second\n"
               "99\n");

    aptdat::AirportIndex index;
    REQUIRE(index.build(aptdat::readSceneryPacks(root.path)));
    CHECK(index.size() == 1);
    CHECK(index.overridden() == 1);
    CHECK(index.find("XDUP")->name == "First");
}

TEST_CASE("index: CRLF, no trailing 99, no final newline", "[index]")
{
    TempRoot root;
    root.write(kGlobalAirports,
               "I\r\n1200 Version\r\n\r\n"
               "1 10 0 0 XCRL CRLF Field\r\n"
               "1302 datum_lat 45.0\r\n"
               "1302 datum_lon -73.5");

    aptdat::AirportIndex index;
    REQUIRE(index.build(aptdat::readSceneryPacks(root.path)));
    const auto *a = index.find("XCRL");
    REQUIRE(a);
    CHECK(a->name == "CRLF Field");
    REQUIRE(a->hasPosition);
    CHECK(a->position.lat == Approx(45.0));
    CHECK(a->position.lon == Approx(-73.5));
}

TEST_CASE("index: cancelled build leaves the index empty", "[index]")
{
    TempRoot root;
    root.write(kGlobalAirports, kGlobalAptDat);

    std::stop_source stop;
    stop.request_stop();

    aptdat::AirportIndex index;
    CHECK_FALSE(index.build(aptdat::readSceneryPacks(root.path), stop.get_token()));
    CHECK(index.size() == 0);
    CHECK(index.files().empty());
}
