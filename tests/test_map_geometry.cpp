#include "aptmap/Camera.h"
#include "aptmap/MapGeometry.h"

#include "aptdat/AptDatParser.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>

using namespace aptmap;
using Catch::Approx;

namespace {

double meshArea(const Mesh &m)
{
    double area = 0;
    for (std::size_t i = 0; i + 2 < m.indices.size(); i += 3) {
        const Vec2 a = m.vertices[m.indices[i]], b = m.vertices[m.indices[i + 1]], c = m.vertices[m.indices[i + 2]];
        area += std::abs((b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y)) * 0.5;
    }
    return area;
}

// 1 m in degrees at the equator (origin of these tests)
constexpr double kM = 1.0 / 111195.08;

aptdat::Airport parse(const char *text)
{
    auto apt = aptdat::parseAirportText(text);
    REQUIRE(apt);
    return *apt;
}

} // namespace

TEST_CASE("projection: metres around the origin and back", "[map]")
{
    const LocalProjection p({48.0, 11.0});
    const Vec2 north = p.toLocal({48.01, 11.0});
    CHECK(north.x == Approx(0.0).margin(1e-3));
    CHECK(north.y == Approx(1111.95).epsilon(1e-4));

    const Vec2 east = p.toLocal({48.0, 11.01});
    CHECK(east.x == Approx(1111.95 * std::cos(48.0 * 3.14159265358979 / 180)).epsilon(1e-4));

    const auto back = p.toGeo({1234.5f, -678.25f});
    const Vec2 again = p.toLocal(back);
    CHECK(again.x == Approx(1234.5).margin(1e-3));
    CHECK(again.y == Approx(-678.25).margin(1e-3));
}

TEST_CASE("classification of surfaces and line types", "[map]")
{
    CHECK(classifySurface(1) == SurfaceClass::Hard);
    CHECK(classifySurface(2) == SurfaceClass::Hard);
    CHECK(classifySurface(25) == SurfaceClass::Hard);
    CHECK(classifySurface(3) == SurfaceClass::Soft);
    CHECK(classifySurface(5) == SurfaceClass::Soft);
    CHECK(classifySurface(13) == SurfaceClass::Water);
    CHECK(classifySurface(15) == SurfaceClass::Transparent);

    CHECK(classifyLine(1) == LineClass::Centreline);
    CHECK(classifyLine(51) == LineClass::Centreline);
    CHECK(classifyLine(3) == LineClass::Edge);
    CHECK(classifyLine(4) == LineClass::RunwayHold);
    CHECK(classifyLine(54) == LineClass::RunwayHold);
    CHECK(classifyLine(6) == LineClass::OtherHold);
    CHECK(classifyLine(22) == LineClass::White);
    CHECK(classifyLine(2) == LineClass::Other);
    // Wide variants like their normal-width lines
    CHECK(classifyLine(10) == LineClass::Centreline);
    CHECK(classifyLine(60) == LineClass::Centreline);
    CHECK(classifyLine(11) == LineClass::Centreline);
    CHECK(classifyLine(12) == LineClass::RunwayHold);
    CHECK(classifyLine(62) == LineClass::RunwayHold);
    CHECK(classifyLine(13) == LineClass::OtherHold);
    CHECK(classifyLine(14) == LineClass::OtherHold);
    CHECK(classifyLine(64) == LineClass::OtherHold);
    CHECK(classifyLine(30) == LineClass::Red);
    CHECK(classifyLine(82) == LineClass::Red);
    CHECK(classifyLine(40) == LineClass::Orange);
    CHECK(classifyLine(91) == LineClass::Blue);
    CHECK(classifyLine(42) == LineClass::Green);
    CHECK(classifyLine(99) == LineClass::Other);

    CHECK(lineWidthMetres(1) == Approx(0.19f));
    CHECK(lineWidthMetres(51) == Approx(0.19f)); // border not counted
    CHECK(lineWidthMetres(19) == Approx(1.09f));
    CHECK(lineWidthMetres(62) == Approx(1.78f));
    CHECK(lineWidthMetres(999) == Approx(0.3f));
}

TEST_CASE("geometry: pavement with a hole is triangulated", "[map]")
{
    // 100 x 100 m square with a 20 x 20 m hole, origin at the equator
    char text[1024];
    std::snprintf(text, sizeof text,
                  "1 0 0 0 XGEO Geo\n"
                  "1302 datum_lat 0\n1302 datum_lon 0\n"
                  "110 1 0.25 0\n"
                  "111 0 0\n111 0 %.9f\n111 %.9f %.9f\n113 %.9f 0\n"
                  "111 %.9f %.9f\n111 %.9f %.9f\n111 %.9f %.9f\n113 %.9f %.9f\n"
                  "99\n",
                  100 * kM, 100 * kM, 100 * kM, 100 * kM,
                  40 * kM, 40 * kM, 60 * kM, 40 * kM, 60 * kM, 60 * kM, 40 * kM, 60 * kM);
    const auto g = buildMapGeometry(parse(text));

    REQUIRE(g.pavements.size() == 1);
    CHECK(g.pavements[0].surface == SurfaceClass::Hard);
    CHECK(g.pavements[0].outlines.size() == 2);
    CHECK(g.pavements[0].mesh.vertices.size() == 8);
    CHECK(meshArea(g.pavements[0].mesh) == Approx(100.0 * 100.0 - 20.0 * 20.0).epsilon(1e-3));
    CHECK(g.bounds.min.x == Approx(0).margin(1e-3));
    CHECK(g.bounds.max.y == Approx(100).epsilon(1e-4));
}

TEST_CASE("geometry: runway rectangle, length and helipad orientation", "[map]")
{
    char text[1024];
    std::snprintf(text, sizeof text,
                  "1 0 0 0 XGEO Geo\n"
                  "1302 datum_lat 0\n1302 datum_lon 0\n"
                  "100 40 1 802 0.25 0 0 0 09 0 0 0 0 1 0 0 0 27 0 %.9f 200 150 1 0 0 0\n"
                  "102 H1 0 0 90 20 10\n"
                  "99\n",
                  1000 * kM);
    const auto g = buildMapGeometry(parse(text));

    REQUIRE(g.runways.size() == 1);
    const auto &r = g.runways[0];
    CHECK(r.names[0] == "09");
    CHECK(r.lengthM == Approx(1000).epsilon(1e-4));
    CHECK(r.widthM == Approx(40));
    // East-west runway: corners 20 m north and south of the centreline
    CHECK(r.corners[0].y == Approx(20).margin(1e-3));
    CHECK(r.corners[3].y == Approx(-20).margin(1e-3));
    CHECK(r.corners[1].x == Approx(1000).epsilon(1e-4));
    // Blast pad beyond 27 (150 m east), none beyond 09
    CHECK(r.blastPadM[0] == 0.0f);
    CHECK(r.blastPadM[1] == Approx(150));
    CHECK(r.outerEnd(0).x == Approx(0).margin(1e-3));
    CHECK(r.outerEnd(1).x == Approx(1150).epsilon(1e-4));
    CHECK(r.blastPads[1][1].x == Approx(1150).epsilon(1e-4));
    CHECK(r.blastPads[1][1].y == Approx(20).margin(1e-3));
    CHECK(r.blastPads[1][3].x == Approx(1000).epsilon(1e-4));
    CHECK(g.bounds.max.x == Approx(1150).epsilon(1e-4));
    // Displaced threshold of 27: 200 m inwards (west), none for 09
    CHECK(r.displacedM[1] == Approx(200));
    CHECK(r.threshold(1).x == Approx(800).epsilon(1e-4));
    CHECK(r.threshold(0).x == Approx(0).margin(1e-3));
    CHECK(r.lengthM == Approx(1000).epsilon(1e-4)); // the runway itself is unchanged
    // Shoulders 8 m wide (802 = 8 m concrete), along runway and blast pad
    CHECK(r.shoulderM == Approx(8));
    CHECK(r.shoulders[0][0].y == Approx(20).margin(1e-3));
    CHECK(r.shoulders[0][2].y == Approx(28).margin(1e-3));
    CHECK(r.shoulders[1][2].y == Approx(-28).margin(1e-3));
    CHECK(r.shoulders[0][2].x == Approx(1150).epsilon(1e-4));
    CHECK(g.bounds.max.y == Approx(28).margin(1e-3));

    REQUIRE(g.helipads.size() == 1);
    // heading 90: length (20 m) along x, width (10 m) along y
    float maxX = 0, maxY = 0;
    for (Vec2 c : g.helipads[0].corners) {
        maxX = std::max(maxX, std::abs(c.x));
        maxY = std::max(maxY, std::abs(c.y));
    }
    CHECK(maxX == Approx(10).margin(1e-3));
    CHECK(maxY == Approx(5).margin(1e-3));
}

TEST_CASE("geometry: painted lines split by line type, gaps without type", "[map]")
{
    char text[1024];
    std::snprintf(text, sizeof text,
                  "1 0 0 0 XGEO Geo\n"
                  "1302 datum_lat 0\n1302 datum_lon 0\n"
                  "120\n"
                  "111 0 0 1\n"          // centreline 0->1
                  "111 0 %.9f 1\n"       // centreline 1->2 (merged)
                  "111 0 %.9f 4\n"       // hold 2->3
                  "111 0 %.9f\n"         // no line 3->4
                  "111 0 %.9f 1\n"       // centreline 4->5
                  "115 0 %.9f\n"
                  "99\n",
                  10 * kM, 20 * kM, 30 * kM, 40 * kM, 50 * kM);
    const auto g = buildMapGeometry(parse(text));

    REQUIRE(g.lines.size() == 3);
    CHECK(g.lines[0].cls == LineClass::Centreline);
    CHECK(g.lines[0].points.size() == 3);
    CHECK(g.lines[0].widthM == Approx(lineWidthMetres(1)));
    CHECK(g.lines[1].cls == LineClass::RunwayHold);
    CHECK(g.lines[1].widthM == Approx(lineWidthMetres(4)));
    CHECK(g.lines[1].points.size() == 2);
    CHECK(g.lines[2].cls == LineClass::Centreline);
    CHECK(g.lines[2].points.front().x == Approx(40).epsilon(1e-4));
}

TEST_CASE("geometry: taxiway edge lights (102 blue, 106 red), also without paint", "[map]")
{
    char text[1024];
    std::snprintf(text, sizeof text,
                  "1 0 0 0 XLIT Lights\n"
                  "1302 datum_lat 0\n1302 datum_lon 0\n"
                  "120\n"
                  "111 0 0 3 102\n"     // edge line + blue lights 0->1
                  "111 0 %.9f 3 102\n"  // 1->2 (merged)
                  "111 0 %.9f 3 106\n"  // red lights 2->3
                  "111 0 %.9f 3\n"      // paint only 3->4
                  "111 0 %.9f 102\n"    // lights only, no paint 4->5
                  "115 0 %.9f\n"
                  "99\n",
                  10 * kM, 20 * kM, 30 * kM, 40 * kM, 50 * kM);
    const auto g = buildMapGeometry(parse(text));

    REQUIRE(g.edgeLights.size() == 3);
    CHECK(g.edgeLights[0].colour == EdgeLight::Blue);
    CHECK(g.edgeLights[0].points.size() == 3);
    CHECK(g.edgeLights[1].colour == EdgeLight::Red);
    CHECK(g.edgeLights[1].points.front().x == Approx(20).epsilon(1e-4));
    CHECK(g.edgeLights[2].colour == EdgeLight::Blue);
    CHECK(g.edgeLights[2].points.front().x == Approx(40).epsilon(1e-4));
    REQUIRE(g.lines.size() == 1);            // the paint 0->4, one edge line
    CHECK(g.lines[0].points.back().x == Approx(40).epsilon(1e-4));
    CHECK(g.bounds.max.x == Approx(50).epsilon(1e-3)); // unpainted lights count for the bounds
}

TEST_CASE("geometry: taxi lines and other lines are separate", "[map]")
{
    CHECK(isTaxiLine(1));
    CHECK(isTaxiLine(14));
    CHECK(isTaxiLine(19));
    CHECK(isTaxiLine(51));
    CHECK(isTaxiLine(64));
    CHECK(isTaxiLine(30));       // red line
    CHECK(isTaxiLine(40));       // orange
    CHECK(isTaxiLine(41));       // blue
    CHECK(isTaxiLine(42));       // green
    CHECK(isTaxiLine(80));       // red, black-bordered
    CHECK(isTaxiLine(92));       // green, black-bordered
    CHECK_FALSE(isTaxiLine(20)); // road edge
    CHECK_FALSE(isTaxiLine(25));
    CHECK_FALSE(isTaxiLine(70));
    CHECK_FALSE(isTaxiLine(75));
    CHECK_FALSE(isTaxiLine(99)); // unknown

    char text[1024];
    std::snprintf(text, sizeof text,
                  "1 0 0 0 XTXO TaxiOther\n"
                  "1302 datum_lat 0\n1302 datum_lon 0\n"
                  "120\n"
                  "111 0 0 1\n"         // taxiway centreline 0->1
                  "111 0 %.9f 20\n"     // road edge 1->2
                  "115 0 %.9f\n"
                  "99\n",
                  10 * kM, 20 * kM);
    const auto g = buildMapGeometry(parse(text));
    REQUIRE(g.lines.size() == 2);
    CHECK(g.lines[0].taxi);
    CHECK_FALSE(g.lines[1].taxi);
}

TEST_CASE("geometry: same line class with different widths is split", "[map]")
{
    char text[512];
    std::snprintf(text, sizeof text,
                  "1 0 0 0 XGEO Geo\n"
                  "1302 datum_lat 0\n1302 datum_lon 0\n"
                  "120\n"
                  "111 0 0 3\n"          // double taxi edge 0->1
                  "111 0 %.9f 19\n"      // taxi hatch 1->2 (also class Edge)
                  "115 0 %.9f\n"
                  "99\n",
                  10 * kM, 20 * kM);
    const auto g = buildMapGeometry(parse(text));

    REQUIRE(g.lines.size() == 2);
    CHECK(g.lines[0].cls == LineClass::Edge);
    CHECK(g.lines[1].cls == LineClass::Edge);
    CHECK(g.lines[0].widthM == Approx(0.42f));
    CHECK(g.lines[1].widthM == Approx(1.09f));
}

TEST_CASE("geometry: taxi network and taxiway labels", "[map]")
{
    // Taxiway A: three edges in a row east (x 0, 200, 420, 640), crossed by C at
    // x 200 and 420 (C: two 100 m stubs north) -> A stretches between the junctions
    char text[2048];
    std::snprintf(text, sizeof text,
                  "1 0 0 0 XGEO Geo\n"
                  "1302 datum_lat 0\n1302 datum_lon 0\n"
                  "1201 0 0 both 0\n"
                  "1201 0 %.9f both 1\n"
                  "1201 0 %.9f both 2\n"
                  "1201 0 %.9f both 3\n"
                  "1201 0 %.9f both 4\n"
                  "1201 %.9f %.9f both 5\n"
                  "1201 %.9f %.9f both 6\n"
                  "1202 0 1 twoway taxiway A\n"
                  "1204 departure 09\n"
                  "1202 1 2 twoway taxiway A\n"
                  "1202 2 3 twoway taxiway A\n"
                  "1202 3 4 twoway taxiway_B B\n"
                  "1202 0 4 twoway runway 09/27\n"
                  "1202 0 99 twoway taxiway Z\n"   // unknown node: skipped
                  "1202 1 5 twoway taxiway C\n"
                  "1202 2 6 twoway taxiway C\n"
                  "99\n",
                  200 * kM, 420 * kM, 640 * kM, 690 * kM, 100 * kM, 200 * kM, 100 * kM, 420 * kM);
    const auto g = buildMapGeometry(parse(text));

    REQUIRE(g.taxiEdges.size() == 7);
    CHECK(g.taxiEdges[0].inActiveZone);
    CHECK_FALSE(g.taxiEdges[1].inActiveZone);
    CHECK(g.taxiEdges[4].isRunway);
    CHECK(g.taxiEdges[0].widthClass == 0);   // "taxiway": no class
    CHECK(g.taxiEdges[3].widthClass == 'B'); // "taxiway_B"
    CHECK_FALSE(g.taxiEdges[3].oneWay);

    std::vector<std::string> names;
    for (const auto &l : g.taxiwayLabels) {
        names.push_back(l.text);
    }
    // A: stretches x 0..200, 200..420 (junctions with C), 420..640, each
    // labelled in its middle (100, 310, 530)
    auto labelsOf = [](const MapGeometry &geo, const std::string &name, double mpp) {
        std::vector<float> xs;
        for (const auto &l : geo.taxiwayLabels) {
            if (l.text == name && taxiwayLabelShown(l, mpp)) {
                xs.push_back(l.pos.x - geo.taxiEdges[0].a.x);
            }
        }
        std::sort(xs.begin(), xs.end());
        return xs;
    };
    const auto a = labelsOf(g, "A", 0.5);
    REQUIRE(a.size() == 3);
    CHECK(a[0] == Approx(100).margin(0.5));
    CHECK(a[1] == Approx(310).margin(0.5));
    CHECK(a[2] == Approx(530).margin(0.5));
    CHECK(labelsOf(g, "C", 0.5).size() == 2);
    // Thinned out by scale: the longest stretches rank first (200..420 and
    // 420..640 tie: file order). Spacing 60 px, at most 300 m:
    // 3.6 m/px = 216 m: 310 and 530 (220 m apart), not 100 (210 m from 310)
    const auto a18 = labelsOf(g, "A", 3.6);
    REQUIRE(a18.size() == 2);
    CHECK(a18[0] == Approx(310).margin(0.5));
    CHECK(a18[1] == Approx(530).margin(0.5));
    CHECK(labelsOf(g, "C", 3.6).size() == 2); // stubs 220 m apart
    // 5 m/px (300 m): one label per taxiway here
    CHECK(labelsOf(g, "A", 5.0).size() == 1);
    CHECK(labelsOf(g, "C", 5.0).size() == 1);
    CHECK(taxiwayLabelSpacingM(1.0) == Approx(60.0));
    CHECK(taxiwayLabelSpacingM(10.0) == Approx(300.0));
    CHECK(std::count(names.begin(), names.end(), "B") == 1);
    CHECK(std::count(names.begin(), names.end(), "09/27") == 0);   // runway edges not labelled
}

TEST_CASE("geometry: empty airport still has bounds", "[map]")
{
    const auto g = buildMapGeometry(parse("1 0 0 0 XEMP Empty\n99\n"));
    CHECK(g.bounds.valid());
    CHECK(g.pavements.empty());
}

TEST_CASE("geometry: parking positions keep size class and operation type", "[map]")
{
    const auto g = buildMapGeometry(parse("1 0 0 0 XPRK Parking\n"
                                          "1300 0.0001 0.0001 90 gate jets Gate 31\n"
                                          "1301 B airline dlh\n"
                                          "1300 0.0002 0.0001 90 tie_down props 7\n"
                                          "99\n"));
    REQUIRE(g.startups.size() == 2);
    CHECK(g.startups[0].name == "Gate 31");
    CHECK(g.startups[0].widthClass == 'B');
    CHECK(g.startups[0].use == ParkingUse::Airline);
    CHECK(g.startups[1].widthClass == 0);
    CHECK(g.startups[1].use == ParkingUse::Unknown);

    CHECK(parkingUse("general_aviation") == ParkingUse::GeneralAviation);
    CHECK(parkingUse("cargo") == ParkingUse::Cargo);
    CHECK(parkingUse("military") == ParkingUse::Military);
    CHECK(parkingUse("none") == ParkingUse::Unknown);
    CHECK(parkingUse("") == ParkingUse::Unknown);
}

TEST_CASE("geometry: convex hull and airport outline", "[map]")
{
    // Square with inner and duplicate points
    const auto hull = convexHull({{0, 0}, {10, 0}, {10, 10}, {0, 10}, {5, 5}, {10, 0}, {5, 0}});
    REQUIRE(hull.size() == 4);
    double area = 0;
    for (std::size_t i = 0; i < hull.size(); ++i) {
        const Vec2 a = hull[i], b = hull[(i + 1) % hull.size()];
        area += 0.5 * (a.x * b.y - b.x * a.y);
    }
    CHECK(area == Approx(100)); // positive: counter-clockwise
    CHECK(convexHull({{1, 1}, {2, 2}}).size() == 2);

    // Outline: hull of everything in the bounds, touching all four sides
    const auto g = buildMapGeometry(parse("1 0 0 0 XOUT Outline\n"
                                          "100 30 1 0 0.25 0 2 1 09 0 0 0 0 1 0 0 0 0 27 0 0.01 0 0 1 0 0 0\n"
                                          "1300 0.004 0.005 90 gate jets 1\n"
                                          "99\n"));
    REQUIRE(g.outline.size() >= 3);
    Bounds ob;
    for (Vec2 p : g.outline) {
        ob.add(p);
    }
    CHECK(ob.min.x == Approx(g.bounds.min.x));
    CHECK(ob.max.x == Approx(g.bounds.max.x));
    CHECK(ob.min.y == Approx(g.bounds.min.y));
    CHECK(ob.max.y == Approx(g.bounds.max.y));
    CHECK(g.contentOutline.size() >= 3);
}

TEST_CASE("camera: transforms, rotation, zoom and fit", "[map]")
{
    const Vec2 vp{800, 600};
    Camera cam;
    cam.centre = {100, 200};
    cam.metresPerPixel = 2.0;

    SECTION("north up: east is right, north is up")
    {
        const Vec2 s = cam.toScreen({110, 200}, vp);
        CHECK(s.x == Approx(405));
        CHECK(s.y == Approx(300));
        CHECK(cam.toScreen({100, 210}, vp).y == Approx(295));
    }

    SECTION("heading 90 up: a point east of the centre is above it")
    {
        cam.headingUpDeg = 90;
        const Vec2 s = cam.toScreen({110, 200}, vp);
        CHECK(s.x == Approx(400).margin(1e-3));
        CHECK(s.y == Approx(295).margin(1e-3));
    }

    SECTION("toLocal inverts toScreen")
    {
        cam.headingUpDeg = 33;
        const Vec2 p{-250.5f, 1234.25f};
        const Vec2 back = cam.toLocal(cam.toScreen(p, vp), vp);
        CHECK(back.x == Approx(p.x).margin(1e-2));
        CHECK(back.y == Approx(p.y).margin(1e-2));
    }

    SECTION("zoomAt keeps the point under the cursor")
    {
        cam.headingUpDeg = 45;
        const Vec2 cursor{123, 456};
        const Vec2 before = cam.toLocal(cursor, vp);
        cam.zoomAt(cursor, 2.0, vp);
        CHECK(cam.metresPerPixel == Approx(1.0));
        const Vec2 after = cam.toLocal(cursor, vp);
        CHECK(after.x == Approx(before.x).margin(1e-2));
        CHECK(after.y == Approx(before.y).margin(1e-2));
    }

    SECTION("pan moves content with the mouse")
    {
        cam.headingUpDeg = 30;
        const Vec2 p{150, 250};
        const Vec2 s0 = cam.toScreen(p, vp);
        cam.pan({10, -20});
        const Vec2 s1 = cam.toScreen(p, vp);
        CHECK(s1.x - s0.x == Approx(10).margin(1e-3));
        CHECK(s1.y - s0.y == Approx(-20).margin(1e-3));
    }

    SECTION("fit shows the whole bounds")
    {
        Bounds b;
        b.add(Vec2{0, 0});
        b.add(Vec2{4000, 1000});
        cam.fit(b, vp, 0.0);
        CHECK(cam.centre.x == Approx(2000));
        CHECK(cam.metresPerPixel == Approx(5.0));   // 4000 m across 800 px
        for (Vec2 c : {Vec2{0, 0}, Vec2{4000, 1000}}) {
            const Vec2 s = cam.toScreen(c, vp);
            CHECK(s.x >= -0.01f);
            CHECK(s.x <= 800.01f);
        }
    }

    SECTION("fit of points is tight at any rotation")
    {
        // A 1000 m square turned 45 deg (diamond): with the view turned 45 deg
        // it is a square on screen. Fitting its bounds would need 1414 m.
        const float h = 707.107f;
        const Vec2 diamond[] = {{0, -h}, {h, 0}, {0, h}, {-h, 0}};
        cam.headingUpDeg = 45;
        cam.fit(diamond, {1000, 1000}, 0.0);
        CHECK(cam.metresPerPixel == Approx(1.0).epsilon(1e-3));
        CHECK(cam.centre.x == Approx(0).margin(0.1));
        CHECK(cam.centre.y == Approx(0).margin(0.1));
        for (Vec2 p : diamond) {
            const Vec2 sp = cam.toScreen(p, {1000, 1000});
            CHECK(sp.x >= -0.5f);
            CHECK(sp.x <= 1000.5f);
            CHECK(sp.y >= -0.5f);
            CHECK(sp.y <= 1000.5f);
        }
        Bounds b;
        for (Vec2 p : diamond) {
            b.add(p);
        }
        cam.fit(b, {1000, 1000}, 0.0);
        CHECK(cam.metresPerPixel == Approx(2.0).epsilon(1e-3)); // the bounds' corners stick out

        // Off-centre points: centred on their extent as seen on screen
        cam.headingUpDeg = 90;
        const Vec2 row[] = {{100, 0}, {300, 0}, {200, 50}};
        cam.fit(row, {1000, 1000}, 0.0);
        const Vec2 mid = cam.toScreen({200, 25}, {1000, 1000});
        CHECK(mid.x == Approx(500).margin(0.5));
        CHECK(mid.y == Approx(500).margin(0.5));
    }

    SECTION("rotate wraps into [0, 360)")
    {
        cam.rotate(-30);
        CHECK(cam.headingUpDeg == Approx(330));
        cam.rotate(400);
        CHECK(cam.headingUpDeg == Approx(10));
    }
}

TEST_CASE("bounds: add, intersects, contains", "[map]")
{
    Bounds a;
    CHECK_FALSE(a.valid());
    a.add(Vec2{0, 0});
    a.add(Vec2{10, 5});
    CHECK(a.valid());
    CHECK(a.contains(Vec2{10, 5}));
    CHECK_FALSE(a.contains(Vec2{10.1f, 5}));

    Bounds b;
    b.add(Vec2{10, 5});       // touching corner
    b.add(Vec2{20, 20});
    CHECK(a.intersects(b));
    CHECK(b.intersects(a));
    Bounds c;
    c.add(Vec2{11, 0});
    c.add(Vec2{12, 1});
    CHECK_FALSE(a.intersects(c));

    Bounds u;
    u.add(a);
    u.add(Bounds{});          // invalid bounds are ignored
    u.add(c);
    CHECK(u.min == Vec2{0, 0});
    CHECK(u.max == Vec2{12, 5});
}

TEST_CASE("geometry: shape bounds and coarse pavement mesh", "[map]")
{
    // Pavement with a curved edge (bezier on the north side), a painted line and a boundary
    char text[2048];
    std::snprintf(text, sizeof text,
                  "1 0 0 0 XGEO Geo\n"
                  "1302 datum_lat 0\n1302 datum_lon 0\n"
                  "110 1 0.25 0\n"
                  "111 0 0\n"
                  "111 0 %.9f\n"
                  "112 %.9f %.9f %.9f %.9f\n"
                  "113 %.9f 0\n"
                  "120\n111 0 0 1\n115 0 %.9f\n"
                  "130\n111 %.9f %.9f\n111 %.9f %.9f\n113 %.9f %.9f\n"
                  "99\n",
                  200 * kM, 200 * kM, 200 * kM, 300 * kM, 100 * kM, 200 * kM,
                  50 * kM,
                  -10 * kM, -10 * kM, -10 * kM, 210 * kM, 310 * kM, 100 * kM);
    const auto g = buildMapGeometry(parse(text));

    REQUIRE(g.pavements.size() == 1);
    const auto &p = g.pavements[0];
    Bounds meshBounds;
    for (Vec2 v : p.mesh.vertices) {
        meshBounds.add(v);
    }
    CHECK(p.bounds.min == meshBounds.min);
    CHECK(p.bounds.max == meshBounds.max);
    CHECK(g.bounds.contains(p.bounds.min));
    CHECK(g.bounds.contains(p.bounds.max));

    // Coarse mesh: fewer vertices, (almost) the same area
    REQUIRE_FALSE(p.coarseMesh.indices.empty());
    CHECK(p.coarseMesh.vertices.size() < p.mesh.vertices.size());
    CHECK(meshArea(p.coarseMesh) == Approx(meshArea(p.mesh)).epsilon(0.02));

    REQUIRE(g.lines.size() == 1);
    CHECK(g.lines[0].bounds.min.x == Approx(0).margin(1e-3));
    CHECK(g.lines[0].bounds.max.x == Approx(50).epsilon(1e-3));

    REQUIRE(g.boundaries.size() == 1);
    CHECK(g.boundaries[0].points.front() == g.boundaries[0].points.back());  // closed
    CHECK(g.boundaries[0].bounds.max.y == Approx(310).epsilon(1e-3));

    // Airport bounds include the boundary, content bounds do not
    CHECK(g.bounds.min.x == Approx(-10).margin(1e-2));
    CHECK(g.bounds.max.y == Approx(310).epsilon(1e-3));
    CHECK(g.contentBounds.min.x == Approx(0).margin(1e-2));
    CHECK(g.contentBounds.max.y < 305.0f);
    CHECK(g.bounds.contains(g.contentBounds.min));
    CHECK(g.bounds.contains(g.contentBounds.max));
}

TEST_CASE("geometry: simplified lines for drawing zoomed out", "[map]")
{
    // Straight line with many points: two remain
    std::vector<Vec2> straight;
    for (int i = 0; i <= 100; ++i) {
        straight.push_back({static_cast<float>(i) * 2.0f, 0.0f});
    }
    CHECK(simplifyPolyline(straight, 0.5f).size() == 2);

    // Arc of radius 100 m in 2 m steps: within the tolerance of the original
    std::vector<Vec2> arc;
    for (int i = 0; i <= 157; ++i) {
        const double a = i * 0.01; // ~1.57 rad = quarter circle
        arc.push_back({static_cast<float>(100 * std::cos(a)), static_cast<float>(100 * std::sin(a))});
    }
    for (const float tol : kLineLodToleranceM) {
        const auto s = simplifyPolyline(arc, tol);
        CHECK(s.size() < arc.size());
        CHECK(length(s.front() - arc.front()) == 0.0f);
        CHECK(length(s.back() - arc.back()) == 0.0f);
        // Every original point within tol (+ float slack) of the simplified line
        for (const Vec2 p : arc) {
            float best = 1e9f;
            for (std::size_t k = 0; k + 1 < s.size(); ++k) {
                const Vec2 d = s[k + 1] - s[k];
                const float len2 = d.x * d.x + d.y * d.y;
                const float t = std::clamp(((p.x - s[k].x) * d.x + (p.y - s[k].y) * d.y) / len2, 0.0f, 1.0f);
                best = std::min(best, length(p - (s[k] + d * t)));
            }
            CHECK(best <= tol + 1e-3f);
        }
    }

    // A line doubling back: the turn point lies on the extension of the chord
    // (distance 0 to the infinite line) but 50 m from the chord segment: kept
    const std::vector<Vec2> back{{0, 0}, {50, 0}, {100, 0}, {75, 0}, {50, 0}};
    const auto b = simplifyPolyline(back, 0.5f);
    CHECK(std::find_if(b.begin(), b.end(), [](Vec2 p) { return p.x == 100.0f; }) != b.end());

    // Level choice: the coarsest within half a pixel
    LineShape line;
    line.points = arc;
    for (std::size_t i = 0; i < kLineLodToleranceM.size(); ++i) {
        line.simplified[i] = simplifyPolyline(arc, kLineLodToleranceM[i]);
    }
    CHECK(&linePointsFor(line, 0.5) == &line.points);         // 0.25 m allowed: full line
    CHECK(&linePointsFor(line, 1.0) == &line.simplified[0]);  // 0.5 m
    CHECK(&linePointsFor(line, 3.0) == &line.simplified[1]);  // 1.5 m
    CHECK(&linePointsFor(line, 10.0) == &line.simplified[2]); // 5 m allowed: 4 m level
    CHECK(line.simplified[2].size() <= line.simplified[1].size());
    CHECK(line.simplified[1].size() <= line.simplified[0].size());
}
