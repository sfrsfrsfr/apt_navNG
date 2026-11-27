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
