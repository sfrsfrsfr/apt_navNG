#include "aptmap/HoverDelay.h"
#include "aptmap/MapSymbols.h"

#include <catch2/catch_test_macros.hpp>

#include <span>
#include <vector>

using namespace aptmap;

TEST_CASE("hover: aircraft hit test uses the drawn symbol size", "[hover]")
{
    Camera cam; // centre (0, 0), 1 m/px, north up
    const Vec2 vp{400, 300};
    // 30 m symbol at 1 m/px: 30 px long, hit within 15 px of its centre
    std::vector<AircraftMarker> traffic{{{0, 0}, 0.0f, 30.0f}, {{100, 0}, 90.0f, 30.0f}};
    CHECK(aircraftAt(traffic, cam, vp, {200, 150}) == 0);
    CHECK(aircraftAt(traffic, cam, vp, {212, 150}) == 0);
    CHECK(aircraftAt(traffic, cam, vp, {216, 150}) == -1);
    CHECK(aircraftAt(traffic, cam, vp, {298, 152}) == 1);
    CHECK(aircraftAt(traffic, cam, vp, {-5, 150}) == -1); // outside the viewport

    // Zoomed out the symbol keeps its 14 px minimum: hit radius at least 8 px
    cam.metresPerPixel = 20.0;
    CHECK(aircraftSymbolPx(traffic[0], cam.metresPerPixel) == 14.0f);
    const std::span<const AircraftMarker> first(traffic.data(), 1); // the other one is 5 px away now
    CHECK(aircraftAt(first, cam, vp, {207, 150}) == 0);
    CHECK(aircraftAt(first, cam, vp, {209, 150}) == -1);

    // Overlapping symbols: the nearest wins
    cam.metresPerPixel = 1.0;
    traffic[1].pos = {10, 0};
    CHECK(aircraftAt(traffic, cam, vp, {208, 150}) == 1);
    CHECK(aircraftAt(traffic, cam, vp, {203, 150}) == 0);
}

TEST_CASE("hover: label only after resting on the same aircraft", "[hover]")
{
    HoverDelay hover(1.0);
    CHECK_FALSE(hover.update(0, 0.0));
    CHECK_FALSE(hover.update(7, 1.0));   // starts here
    CHECK_FALSE(hover.update(7, 1.9));
    CHECK(hover.update(7, 2.0));
    CHECK(hover.update(7, 5.0));         // stays while hovered
    CHECK_FALSE(hover.update(8, 5.5));   // another aircraft: restart
    CHECK_FALSE(hover.update(8, 6.4));
    CHECK(hover.update(8, 6.5));
    CHECK_FALSE(hover.update(0, 6.6));   // mouse left
    CHECK_FALSE(hover.update(8, 6.7));   // back: restart
    CHECK(hover.update(8, 7.7));
}

TEST_CASE("hover: parking hit test only where the symbols are drawn", "[hover]")
{
    Camera cam; // 1 m/px: 12 px symbol, hit within 8 px (minimum)
    const Vec2 vp{400, 300};
    std::vector<StartupShape> parking(2);
    parking[0].pos = {0, 0};
    parking[1].pos = {50, 0};
    CHECK(aircraftAt({}, cam, vp, {200, 150}) == -1);
    CHECK(parkingAt(parking, cam, vp, {205, 150}) == 0);
    CHECK(parkingAt(parking, cam, vp, {209, 150}) == -1);
    CHECK(parkingAt(parking, cam, vp, {247, 150}) == 1);
    cam.metresPerPixel = 0.1; // 40 px symbol (maximum): within 24 px
    CHECK(parkingSymbolPx(cam.metresPerPixel) == 40.0f);
    CHECK(parkingAt(parking, cam, vp, {223, 150}) == 0);
    cam.metresPerPixel = 6.0; // dots: still hit within 8 px (the other one is 8 px away now)
    CHECK(parkingSymbolPx(cam.metresPerPixel) == 4.0f);
    const std::span<const StartupShape> first(parking.data(), 1);
    CHECK(parkingAt(first, cam, vp, {207, 150}) == 0);
    CHECK(parkingAt(first, cam, vp, {209, 150}) == -1);
    cam.metresPerPixel = 8.0; // not drawn
    CHECK(parkingAt(parking, cam, vp, {200, 150}) == -1);
}

TEST_CASE("hover: parking label text", "[hover]")
{
    StartupShape s;
    s.type = aptdat::StartupType::Gate;
    s.name = "Gate 31";
    s.widthClass = 'B';
    s.use = ParkingUse::Airline;
    CHECK(parkingLabel(s) == "Gate 31\nB, Airline");
    s.use = ParkingUse::GeneralAviation;
    CHECK(parkingLabel(s) == "Gate 31\nB, GA");
    s.use = ParkingUse::Military;
    CHECK(parkingLabel(s) == "Gate 31\nB, Mil");
    s.use = ParkingUse::Cargo;
    s.widthClass = 0;
    CHECK(parkingLabel(s) == "Gate 31\nCargo");
    s.use = ParkingUse::Unknown;
    CHECK(parkingLabel(s) == "Gate 31"); // no 1301 details: one line
    s.widthClass = 'E';
    CHECK(parkingLabel(s) == "Gate 31\nE");
    s.name.clear();
    s.widthClass = 0;
    CHECK(parkingLabel(s) == "Gate");
    s.type = aptdat::StartupType::TieDown;
    CHECK(parkingLabel(s) == "Tie-down");
}

TEST_CASE("parking: natural name order", "[parking]")
{
    CHECK(naturalLess("A2", "A10"));
    CHECK_FALSE(naturalLess("A10", "A2"));
    CHECK(naturalLess("A10", "B1"));
    CHECK(naturalLess("a1", "B1"));      // letters case-insensitive
    CHECK(naturalLess("9", "10"));
    CHECK(naturalLess("101", "113B"));
    CHECK(naturalLess("113", "113B"));   // shorter first
    CHECK(naturalLess("V07", "V8"));     // leading zeros do not count
    CHECK_FALSE(naturalLess("C3", "C3"));
}

TEST_CASE("parking: grouped GA, Airline, Cargo, Mil, Other, each in natural order", "[parking]")
{
    std::vector<StartupShape> s(7);
    s[0].name = "A10"; s[0].use = ParkingUse::Airline;
    s[1].name = "C1";  s[1].use = ParkingUse::Cargo;
    s[2].name = "A2";  s[2].use = ParkingUse::Airline;
    s[3].name = "G7";  s[3].use = ParkingUse::GeneralAviation;
    s[4].name = "";    s[4].use = ParkingUse::Unknown; s[4].type = aptdat::StartupType::Hangar;
    s[5].name = "A9";  s[5].use = ParkingUse::Airline;
    s[6].name = "X";   s[6].use = ParkingUse::Unknown;
    const auto groups = groupParkings(s);
    REQUIRE(groups.size() == 4); // no Mil group
    CHECK(groups[0].use == ParkingUse::GeneralAviation);
    CHECK(groups[0].indices == std::vector<int>{3});
    CHECK(groups[1].use == ParkingUse::Airline);
    CHECK(groups[1].indices == std::vector<int>{2, 5, 0}); // A2, A9, A10
    CHECK(groups[2].use == ParkingUse::Cargo);
    CHECK(groups[3].use == ParkingUse::Unknown);
    CHECK(groups[3].indices == std::vector<int>{4, 6});    // "Hangar" < "X"
    CHECK(std::string(parkingUseName(ParkingUse::Military)) == "Mil");
    CHECK(parkingName(s[4]) == "Hangar");
}

TEST_CASE("hover: taxi network segments, hit test and label", "[hover]")
{
    Camera cam; // 1 m/px, north up, centre (0, 0)
    const Vec2 vp{400, 300};
    std::vector<TaxiEdgeShape> edges(2);
    edges[0].a = {-100, 0};
    edges[0].b = {100, 0};
    edges[0].name = "A3";
    edges[0].widthClass = 'C';
    edges[1].a = {0, -100}; // crossing at the centre
    edges[1].b = {0, -40};
    edges[1].isRunway = true;
    edges[1].name = "08L/26R";
    CHECK(taxiEdgeAt(edges, cam, vp, {250, 154}) == 0);   // 4 px off segment 0
    CHECK(taxiEdgeAt(edges, cam, vp, {250, 157}) == -1);  // 7 px off: too far
    CHECK(taxiEdgeAt(edges, cam, vp, {201, 220}) == 1);   // on segment 1 (y down = south)
    CHECK(taxiEdgeAt(edges, cam, vp, {-1, 150}) == -1);   // outside the viewport

    CHECK(taxiEdgeLabel(edges[0]) == "A3\nC (36 m)");
    CHECK(taxiEdgeLabel(edges[1]) == "Runway 08L/26R");
    edges[0].widthClass = 0;
    edges[0].oneWay = true;
    edges[0].name.clear();
    CHECK(taxiEdgeLabel(edges[0]) == "Taxiway (unnamed)\nNo width class\none-way");

    CHECK(maxWingspanForClass('A') == 15.0);
    CHECK(maxWingspanForClass('F') == 80.0);
    CHECK(maxWingspanForClass(0) == 0.0);
}
