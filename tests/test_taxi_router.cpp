#include "aptmap/TaxiRouter.h"

#include "aptdat/AptDatParser.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

using namespace aptmap;
using Catch::Approx;

namespace {

constexpr double kM = 1.0 / 111195.08; // 1 m in degrees at the equator (datum 0/0)

// Square A(0,0) B(100,0) C(100,100) D(0,100), metres east / north.
// A-B taxiway "A", B-C taxiway "B" (oneway optional), A-D runway, D-C taxiway "C".
// Width classes: A-B `abClass`, the others C.
std::string square(bool bcOneWayBackwards, char abClass = 'C')
{
    char text[1024];
    std::snprintf(text, sizeof text,
                  "1 0 0 0 XRTE Route\n"
                  "1302 datum_lat 0\n1302 datum_lon 0\n"
                  "1201 0 0 both 0 A\n"
                  "1201 0 %.9f both 1 B\n"
                  "1201 %.9f %.9f both 2 C\n"
                  "1201 %.9f 0 both 3 D\n"
                  "1202 0 1 twoway taxiway_%c A\n"
                  "%s"
                  "1202 0 3 twoway runway 09/27\n"
                  "1202 3 2 twoway taxiway_C C\n"
                  "99\n",
                  100 * kM, 100 * kM, 100 * kM, 100 * kM, abClass,
                  bcOneWayBackwards ? "1202 2 1 oneway taxiway_C B\n" : "1202 1 2 twoway taxiway_C B\n");
    return text;
}

struct Fixture {
    aptdat::Airport apt;
    MapGeometry     geo;
    explicit Fixture(const std::string &text)
    {
        auto parsed = aptdat::parseAirportText(text);
        REQUIRE(parsed);
        apt = *parsed;
        geo = buildMapGeometry(apt);
    }
    Vec2 at(double east, double north) const { return geo.projection.toLocal({north * kM, east * kM}); }
};

} // namespace

TEST_CASE("taxi route: network, runway avoided, names along the way", "[route]")
{
    const Fixture f(square(false));
    // From just south of A to a parking position east of C
    const auto r = planTaxiRoute(f.apt, f.geo, f.at(0, -10), f.at(110, 100));
    REQUIRE(r.ok);
    CHECK(r.source == TaxiRoute::Source::Network);
    CHECK(r.taxiways == std::vector<std::string>{"A", "B"}); // not over the runway (same length, but costlier)
    CHECK(r.lengthM == Approx(10 + 200 + 10).margin(0.5));
    CHECK(length(r.points.front() - f.at(0, -10)) < 0.01);
    CHECK(length(r.points.back() - f.at(110, 100)) < 0.01);
}

TEST_CASE("taxi route: one-way edges are respected", "[route]")
{
    const Fixture f(square(true)); // B may only be taxied from C to B
    const auto r = planTaxiRoute(f.apt, f.geo, f.at(0, -10), f.at(110, 100));
    REQUIRE(r.ok);
    CHECK(r.taxiways == std::vector<std::string>{"09/27", "C"}); // has to take the runway
}

TEST_CASE("taxi route: start and end on the same edge", "[route]")
{
    const Fixture f(square(false));
    const auto r = planTaxiRoute(f.apt, f.geo, f.at(20, -5), f.at(80, -5));
    REQUIRE(r.ok);
    CHECK(r.lengthM == Approx(5 + 60 + 5).margin(0.5));
    CHECK(r.taxiways == std::vector<std::string>{"A"});
}

TEST_CASE("taxi route: errors", "[route]")
{
    const Fixture f(square(false));
    const auto far = planTaxiRoute(f.apt, f.geo, f.at(0, -1000), f.at(110, 100));
    CHECK_FALSE(far.ok);
    CHECK(far.error.find("aircraft") != std::string::npos);

    const Fixture empty("1 0 0 0 XEMP Empty\n1302 datum_lat 0\n1302 datum_lon 0\n99\n");
    const auto none = planTaxiRoute(empty.apt, empty.geo, {0, 0}, {10, 10});
    CHECK_FALSE(none.ok);
    CHECK(none.error.find("no taxi route network") != std::string::npos);
}

TEST_CASE("taxi route: without a network along the taxi lines (T-junction joined)", "[route]")
{
    // Centreline west-east (0,0)-(200,0); a second one from 3 m north of it at
    // x=100 up to (100,100): its end is joined to the first line
    char text[1024];
    std::snprintf(text, sizeof text,
                  "1 0 0 0 XLIN Lines\n"
                  "1302 datum_lat 0\n1302 datum_lon 0\n"
                  "120\n111 0 0 1\n115 0 %.9f\n"
                  "120\n111 %.9f %.9f 1\n115 %.9f %.9f\n"
                  "120\n111 %.9f 0 3\n115 %.9f %.9f\n" // an edge line: not followed
                  "99\n",
                  200 * kM, 3 * kM, 100 * kM, 100 * kM, 100 * kM, -20 * kM, -20 * kM, 200 * kM);
    const Fixture f(text);
    const auto r = planTaxiRoute(f.apt, f.geo, f.at(0, -5), f.at(100, 110));
    REQUIRE(r.ok);
    CHECK(r.source == TaxiRoute::Source::Lines);
    CHECK(r.taxiways.empty());
    CHECK(r.lengthM == Approx(5 + 100 + 3 + 97 + 10).margin(1.0));

    // The other line is not a guide line: unreachable target farther than the snap -> via the T only
    const auto back = planTaxiRoute(f.apt, f.geo, f.at(100, 110), f.at(200, -5));
    REQUIRE(back.ok);
    CHECK(back.lengthM == Approx(10 + 97 + 3 + 100 + 5).margin(1.0));
}

TEST_CASE("taxi route: aircraft size against taxiway width classes", "[route]")
{
    const Fixture f(square(false, 'B')); // taxiway A only class B
    RouteOptions opt;

    opt.aircraftClass = 'C'; // too wide for A: around over the runway and C
    auto r = planTaxiRoute(f.apt, f.geo, f.at(0, -10), f.at(110, 100), opt);
    REQUIRE(r.ok);
    CHECK(r.sizeChecked);
    CHECK(r.taxiways == std::vector<std::string>{"09/27", "C"});
    CHECK(r.narrowTaxiways.empty());

    opt.aircraftClass = 'B'; // fits: the short way
    r = planTaxiRoute(f.apt, f.geo, f.at(0, -10), f.at(110, 100), opt);
    REQUIRE(r.ok);
    CHECK(r.sizeChecked);
    CHECK(r.taxiways == std::vector<std::string>{"A", "B"});

    opt.aircraftClass = 'E'; // wider than every taxiway: still a route, the narrow ones listed
    r = planTaxiRoute(f.apt, f.geo, f.at(0, -10), f.at(110, 100), opt);
    REQUIRE(r.ok);
    CHECK_FALSE(r.sizeChecked);
    CHECK(r.taxiways == std::vector<std::string>{"A", "B"});
    CHECK(r.narrowTaxiways == std::vector<std::string>{"A", "B"});

    opt.aircraftClass = 0; // unknown aircraft: no check
    r = planTaxiRoute(f.apt, f.geo, f.at(0, -10), f.at(110, 100), opt);
    REQUIRE(r.ok);
    CHECK(r.sizeChecked);
    CHECK(r.taxiways == std::vector<std::string>{"A", "B"});
}

TEST_CASE("taxi route: size class from the wingspan", "[route]")
{
    CHECK(sizeClassForWingspan(0) == 0);
    CHECK(sizeClassForWingspan(11.0) == 'A');   // C172
    CHECK(sizeClassForWingspan(15.0) == 'B');
    CHECK(sizeClassForWingspan(35.8) == 'C');   // A320
    CHECK(sizeClassForWingspan(36.0) == 'D');
    CHECK(sizeClassForWingspan(64.8) == 'E');   // B777-300ER
    CHECK(sizeClassForWingspan(79.8) == 'F');   // A380
    CHECK(sizeClassForWingspan(90.0) == 'F');
}

TEST_CASE("taxi route: stand next to its one-way exit lane is reached over its entry lane", "[route]")
{
    // Taxiway A along y = 0 (nodes at x = 0, 60, 160, 200). Entry lane L1
    // two-way from (60,0) to a dead end at (90,50); exit lane L2 one-way from
    // a dead end at (120,50) to (160,0). The stand at (112,55) is nearest to
    // the exit lane (which cannot be entered), the entry lane is a bit farther.
    char text[2048];
    std::snprintf(text, sizeof text,
                  "1 0 0 0 XSTD Stand\n"
                  "1302 datum_lat 0\n1302 datum_lon 0\n"
                  "1201 0 0 both 0\n"
                  "1201 0 %.9f both 2\n"
                  "1201 0 %.9f both 3\n"
                  "1201 0 %.9f both 1\n"
                  "1201 %.9f %.9f both 4\n"
                  "1201 %.9f %.9f both 5\n"
                  "1202 0 2 twoway taxiway_C A\n"
                  "1202 2 3 twoway taxiway_C A\n"
                  "1202 3 1 twoway taxiway_C A\n"
                  "1202 2 4 twoway taxiway_C L1\n"
                  "1202 5 3 oneway taxiway_C L2\n"
                  "99\n",
                  60 * kM, 160 * kM, 200 * kM, 50 * kM, 90 * kM, 50 * kM, 120 * kM);
    const Fixture f(text);
    const auto r = planTaxiRoute(f.apt, f.geo, f.at(0, -5), f.at(112, 55));
    REQUIRE(r.ok);
    CHECK(r.taxiways == std::vector<std::string>{"A", "L1"});

    // Leaving the stand: out over the exit lane (nearest, and allowed this way)
    const auto out = planTaxiRoute(f.apt, f.geo, f.at(112, 55), f.at(200, -5));
    REQUIRE(out.ok);
    CHECK(out.taxiways == std::vector<std::string>{"L2", "A"});
}

namespace {

// Like EDDM 606: taxiway R along y = 120 and S along y = -75 (x -200..200),
// joined by C at x = -200. A stand at (0,0) has a lead-in line (centreline,
// type 1) running north from it to y = leadTop; S is the closer taxiway.
std::string standLeadIn(double leadTop)
{
    char text[2048];
    std::snprintf(text, sizeof text,
                  "1 0 0 0 XLED LeadIn\n"
                  "1302 datum_lat 0\n1302 datum_lon 0\n"
                  "1201 %.9f %.9f both 0\n"  // R west
                  "1201 %.9f %.9f both 1\n"  // R east
                  "1201 %.9f %.9f both 2\n"  // S west
                  "1201 %.9f %.9f both 3\n"  // S east
                  "1202 0 1 twoway taxiway_C R\n"
                  "1202 2 3 twoway taxiway_C S\n"
                  "1202 2 0 twoway taxiway_C C\n"
                  "120\n111 %.9f 0 1\n115 0 0\n" // lead-in from (0, leadTop) to the stand
                  "99\n",
                  120 * kM, -200 * kM, 120 * kM, 200 * kM, -75 * kM, -200 * kM, -75 * kM, 200 * kM, leadTop * kM);
    return text;
}

} // namespace

TEST_CASE("taxi route: the last stretch follows the stand's lead-in line", "[route]")
{
    auto check = [](double leadTop, const char *what) {
        INFO(what);
        const Fixture f(standLeadIn(leadTop));
        const auto r = planTaxiRoute(f.apt, f.geo, f.at(-200, -80), f.at(0, 0));
        REQUIRE(r.ok);
        // Arrives along the lead-in from the north: the point before the stand
        // is on the line (x = 0, north of the stand), not on taxiway S
        REQUIRE(r.points.size() >= 3);
        bool alongLine = false;
        for (std::size_t i = 0; i + 1 < r.points.size(); ++i) {
            const Vec2 p = r.points[i];
            alongLine |= std::abs(p.x) < 1.0f && p.y > 50.0f;
            CHECK_FALSE((p.y < -60.0f && p.x > -150.0f)); // never along S towards the stand
        }
        CHECK(alongLine);
        CHECK(std::find(r.taxiways.begin(), r.taxiways.end(), "R") != r.taxiways.end());
    };
    check(120.0, "lead-in starts on taxiway R");
    check(150.0, "lead-in crosses taxiway R between its points");
    check(90.0, "lead-in ends 30 m short of taxiway R");
}

namespace {

// Like the EDDM 805 rows: taxiway R along y = 100 (x 0..400); a two-way lane
// from R down to the row at x = 300; a one-way exit lane from the row up to R
// at x = 50 (optional), with a painted line beside it; the row line (one long
// straight guide line) along y = 0 from x = 0 to 400.
std::string standRow(bool exitLane)
{
    char text[3072];
    std::snprintf(text, sizeof text,
                  "1 0 0 0 XROW Row\n"
                  "1302 datum_lat 0\n1302 datum_lon 0\n"
                  "1201 %.9f 0 both 0\n"           // R west (0,100)
                  "1201 %.9f %.9f both 1\n"        // R at x = 50
                  "1201 %.9f %.9f both 2\n"        // R at x = 300
                  "1201 %.9f %.9f both 3\n"        // R east (400,100)
                  "1201 %.9f %.9f both 4\n"        // lane foot (300,5)
                  "1201 %.9f %.9f both 5\n"        // exit lane foot (50,5)
                  "1202 0 1 twoway taxiway_C R\n"
                  "1202 1 2 twoway taxiway_C R\n"
                  "1202 2 3 twoway taxiway_C R\n"
                  "1202 2 4 twoway taxiway_C L\n"
                  "%s"
                  "120\n111 0 0 1\n115 0 %.9f\n"   // row line (0,0) -> (400,0)
                  "120\n111 %.9f %.9f 1\n115 0 %.9f\n" // painted line beside the exit lane (50,100) -> (50,0)
                  "99\n",
                  100 * kM, 100 * kM, 50 * kM, 100 * kM, 300 * kM, 100 * kM, 400 * kM, 5 * kM, 300 * kM, 5 * kM, 50 * kM,
                  exitLane ? "1202 5 1 oneway taxiway_C X\n" : "", 400 * kM, 100 * kM, 50 * kM, 50 * kM);
    return text;
}

} // namespace

TEST_CASE("taxi route: several joins on one long line, no detour over its end", "[route]")
{
    // From R down the lane at x = 300, then west along the row line to the
    // stand at x = 100: about 5 + 95 + 5 + 200 + 3 m. Over the line's west end
    // and back it would be ~200 m longer.
    const Fixture f(standRow(false));
    const auto r = planTaxiRoute(f.apt, f.geo, f.at(300, 105), f.at(100, 3));
    REQUIRE(r.ok);
    CHECK(r.lengthM < 340.0);
    for (const Vec2 p : r.points) {
        CHECK(p.x > 90.0f); // never west of the stand
    }
}

TEST_CASE("taxi route: a painted line beside a one-way lane is one-way too", "[route]")
{
    // Start on R right above the exit lane (one-way from the row up to R) and
    // its painted line: down there would be short but against the lane. The
    // route has to go round over R and the two-way lane at x = 300.
    const Fixture f(standRow(true));
    const auto r = planTaxiRoute(f.apt, f.geo, f.at(50, 105), f.at(100, 3));
    REQUIRE(r.ok);
    CHECK(r.lengthM > 400.0);
    for (std::size_t i = 0; i + 1 < r.points.size(); ++i) {
        const Vec2 p = r.points[i], q = r.points[i + 1];
        // a step down along the exit lane past its middle (y = 50)
        const bool downTheExit = std::abs(p.x - 50.0f) < 8.0f && std::abs(q.x - 50.0f) < 8.0f && p.y > 50.0f && q.y < 50.0f;
        CHECK_FALSE(downTheExit);
    }
    // Leaving the row: up the exit lane is allowed (and short)
    const auto out = planTaxiRoute(f.apt, f.geo, f.at(60, 3), f.at(50, 105));
    REQUIRE(out.ok);
    CHECK(out.lengthM < 150.0);
}

namespace {

// The square with a stand "Stand 1" east of C and a runway end "09" at A
std::string squareWithStand(bool bcOneWayBackwards)
{
    std::string text = square(bcOneWayBackwards);
    char rows[512];
    std::snprintf(rows, sizeof rows,
                  "100 30 1 0 0.25 0 0 0 09 %.9f %.9f 0 0 0 0 0 0 27 %.9f %.9f 0 0 0 0 0 0\n"
                  "1300 %.9f %.9f 270 gate jets Stand 1\n",
                  50 * kM, -300 * kM, 50 * kM, -200 * kM, 100 * kM, 110 * kM);
    text.insert(text.find("99\n"), rows);
    return text;
}

} // namespace

TEST_CASE("manual route: parsing taxiways and the destination", "[route]")
{
    const Fixture f(squareWithStand(false));
    REQUIRE(f.geo.startups.size() == 1);
    auto spec = parseManualRoute(f.geo, " a , B,stand 1 ");
    CHECK(spec.taxiways == std::vector<std::string>{"A", "B"});
    CHECK(spec.destination == Destination::parking(0));
    CHECK(spec.unknown.empty());
    CHECK(spec.incomplete.empty());

    spec = parseManualRoute(f.geo, "A, X, B, St");
    CHECK(spec.taxiways == std::vector<std::string>{"A", "B"});
    CHECK(spec.unknown == std::vector<std::string>{"X"});
    CHECK(spec.incomplete == "St");
    CHECK(!spec.destination);

    spec = parseManualRoute(f.geo, "27, C, rwy 09");     // runway taxiway by one of its ends
    CHECK(spec.taxiways == std::vector<std::string>{"09/27", "C"});
    CHECK(spec.destination == Destination::runwayEnd(0, 0));
    CHECK(parseManualRoute(f.geo, "A,").taxiways == std::vector<std::string>{"A"}); // trailing comma
}

TEST_CASE("manual route: along the entered taxiways to the destination", "[route]")
{
    const Fixture f(squareWithStand(false));
    auto plan = [&](const char *text) { return planManualRoute(f.apt, f.geo, f.at(0, -10), parseManualRoute(f.geo, text)); };

    auto r = plan("A, B, Stand 1");
    REQUIRE(r.ok);
    CHECK(r.toDestination);
    CHECK(r.taxiways == std::vector<std::string>{"A", "B"});
    CHECK(r.lengthM == Approx(10 + 200 + 10).margin(0.5));
    CHECK(r.warnings.empty());

    // The automatic route avoids the runway; a manual one takes it if entered
    r = plan("09, C, Stand 1");
    REQUIRE(r.ok);
    CHECK(r.taxiways == std::vector<std::string>{"09/27", "C"});

    // Taxiways not entered are used to get to the first one, and listed
    r = plan("B, Stand 1");
    REQUIRE(r.ok);
    CHECK(r.taxiways == std::vector<std::string>{"A", "B"});
    REQUIRE(r.warnings.size() == 1);
    CHECK(r.warnings[0].find("Also via A") != std::string::npos);
}

TEST_CASE("manual route: without a destination yet, up to the last taxiway", "[route]")
{
    const Fixture f(squareWithStand(false));
    auto plan = [&](const char *text) { return planManualRoute(f.apt, f.geo, f.at(0, -10), parseManualRoute(f.geo, text)); };

    auto r = plan("A");
    REQUIRE(r.ok);
    CHECK(!r.toDestination);
    CHECK(length(r.points.back() - f.at(0, 0)) < 0.5); // joins A at its end next to the aircraft
    REQUIRE(r.openTaxiway.size() == 2);                // all of A

    r = plan("A, B, Sta");
    REQUIRE(r.ok);
    CHECK(length(r.points.back() - f.at(100, 0)) < 0.5); // along A to where B begins
    CHECK(r.taxiways == std::vector<std::string>{"A"});
    CHECK(r.openTaxiway.size() == 2);
    REQUIRE(r.warnings.size() == 1); // "Sta" names nothing (yet)
}

TEST_CASE("manual route: gaps between the entered taxiways are filled", "[route]")
{
    const Fixture f(squareWithStand(false));
    auto plan = [&](const char *text) { return planManualRoute(f.apt, f.geo, f.at(0, -10), parseManualRoute(f.geo, text)); };

    // A and C do not meet: filled with B (cheaper than the runway), and listed
    auto r = plan("A, C");
    REQUIRE(r.ok);
    CHECK(length(r.points.back() - f.at(100, 100)) < 0.5); // joins C at its east end
    CHECK(r.taxiways == std::vector<std::string>{"A", "B"});
    REQUIRE(!r.warnings.empty());
    CHECK(r.warnings[0].find("Also via B") != std::string::npos);
}

namespace {

// Like LROP 223 "C1, 26R": the aircraft on taxiway K (y = 0, x -300..300),
// taxiways N (x = -300) and P (x = 300) north to Q (y = 300, x -300..600), a
// stand east of Q's end. A painted centreline runs along N and Q (from K's
// west end to Q's east end), none along P.
std::string branches()
{
    char text[3072];
    std::snprintf(text, sizeof text,
                  "1 0 0 0 XBRA Branches\n"
                  "1302 datum_lat 0\n1302 datum_lon 0\n"
                  "1201 0 %.9f both 0\n"           // K west (-300,0)
                  "1201 0 %.9f both 1\n"           // K east (300,0)
                  "1201 %.9f %.9f both 2\n"        // Q west (-300,300)
                  "1201 %.9f %.9f both 3\n"        // Q at P (300,300)
                  "1201 %.9f %.9f both 4\n"        // Q east (600,300)
                  "1202 0 1 twoway taxiway_C K\n"
                  "1202 0 2 twoway taxiway_C N\n"
                  "1202 1 3 twoway taxiway_C P\n"
                  "1202 2 3 twoway taxiway_C Q\n"
                  "1202 3 4 twoway taxiway_C Q\n"
                  "120\n111 0 %.9f 1\n111 %.9f %.9f 1\n115 %.9f %.9f\n" // centreline along N and Q
                  "1300 %.9f %.9f 270 gate jets Stand 1\n"
                  "99\n",
                  -300 * kM, 300 * kM, 300 * kM, -300 * kM, 300 * kM, 300 * kM, 300 * kM, 600 * kM, -300 * kM,
                  300 * kM, -300 * kM, 300 * kM, 600 * kM, 300 * kM, 610 * kM);
    return text;
}

} // namespace

TEST_CASE("manual route: a painted line along a taxiway counts as that taxiway", "[route]")
{
    // After K, N and Q are not entered (3x) like P: the centreline along N
    // and Q must not make that way cheap (it would be, as an unnamed line).
    const Fixture f(branches());
    const auto r = planManualRoute(f.apt, f.geo, f.at(0, -5), parseManualRoute(f.geo, "K, Stand 1"));
    REQUIRE(r.ok);
    CHECK(r.taxiways == std::vector<std::string>{"K", "P", "Q"});
    for (const Vec2 p : r.points) {
        CHECK(p.x > -10.0f); // never out to N
    }

    // Entered, the line along N and Q is taxied as N and Q
    const auto n = planManualRoute(f.apt, f.geo, f.at(0, -5), parseManualRoute(f.geo, "K, N, Q, Stand 1"));
    REQUIRE(n.ok);
    CHECK(n.taxiways == std::vector<std::string>{"K", "N", "Q"});
    CHECK(n.warnings.empty());
}

TEST_CASE("manual route: in a gap, unnamed pieces cost as much as other taxiways", "[route]")
{
    // Like EGKK 19 "W, ...": taxiway N north from (0,0) to (0,200), W east
    // from there. A painted curve (no taxiway beside it) bulges 20 m off N
    // from (0,50) over (20,100) to (0,150). Before W everything is a gap: the
    // curve (108 m) must not be taken instead of N (100 m), as it would if
    // only N counted 3x.
    char text[2048];
    std::snprintf(text, sizeof text,
                  "1 0 0 0 XGAP Gap\n"
                  "1302 datum_lat 0\n1302 datum_lon 0\n"
                  "1201 0 0 both 0\n"
                  "1201 %.9f 0 both 1\n"
                  "1201 %.9f %.9f both 2\n"
                  "1202 0 1 twoway taxiway_C N\n"
                  "1202 1 2 twoway taxiway_C W\n"
                  "120\n111 %.9f 0 1\n111 %.9f %.9f 1\n115 %.9f 0\n" // the curve
                  "99\n",
                  200 * kM, 200 * kM, 100 * kM, 50 * kM, 100 * kM, 20 * kM, 150 * kM);
    const Fixture f(text);
    const auto r = planManualRoute(f.apt, f.geo, f.at(0, -5), parseManualRoute(f.geo, "W"));
    REQUIRE(r.ok);
    CHECK(length(r.points.back() - f.at(0, 200)) < 0.5f); // joins W at its west end
    for (const Vec2 p : r.points) {
        CHECK(std::abs(p.x) < 1.0f); // straight along N
    }
    CHECK(r.taxiways == std::vector<std::string>{"N"});
}

TEST_CASE("manual route: one-way taxiways and errors", "[route]")
{
    const Fixture f(squareWithStand(true)); // B only from C to B
    auto plan = [&](const char *text) { return planManualRoute(f.apt, f.geo, f.at(0, -10), parseManualRoute(f.geo, text)); };

    // B cannot be entered from A's end: reached at C (over the runway and C) and taxied towards A's end
    auto r = plan("A, B");
    REQUIRE(r.ok);
    CHECK(length(r.points.back() - f.at(100, 100)) < 0.5);
    r = plan("B, Stand 1");
    REQUIRE(r.ok);
    CHECK(std::find(r.taxiways.begin(), r.taxiways.end(), "B") != r.taxiways.end());

    // Typos are errors, wherever they are
    r = plan("A, X, Stand 1");
    CHECK(!r.ok);
    CHECK(r.error == "No taxiway named X.");
    r = plan("A, X");
    REQUIRE(r.ok); // still being typed: up to A, with a note
    REQUIRE(r.warnings.size() == 1);
    CHECK(r.warnings[0].find("\"X\"") != std::string::npos);
    CHECK(!plan("").ok);
    CHECK(plan("Stand 1").ok); // destination only: the automatic route
}

namespace {

// The square with a stand on taxiway C (D - C, y = 100) at x = 50, facing `headingDeg`
std::string squareWithStandOnC(double headingDeg)
{
    std::string text = square(false);
    char row[128];
    std::snprintf(row, sizeof row, "1300 %.9f %.9f %.1f gate jets S\n", 100 * kM, 50 * kM, headingDeg);
    text.insert(text.find("99\n"), row);
    return text;
}

} // namespace

TEST_CASE("taxi route: a stand reachable from both sides is entered the way it faces", "[route]")
{
    // From south of A: over A and B, C is reached at its east end (250 m, arriving
    // westbound); over the runway (5 x 100 m) at its west end (eastbound)
    const auto lastLegX = [](const TaxiRoute &r) { // < 0: came from the west
        for (std::size_t k = r.points.size() - 1; k > 0; --k) {
            if (std::abs(r.points[k - 1].x - r.points.back().x) > 1.0f) {
                return r.points[k - 1].x - r.points.back().x;
            }
        }
        return 0.0f;
    };
    {
        const Fixture f(squareWithStandOnC(270.0)); // faces west: the short way fits
        const auto r = planTaxiRouteTo(f.apt, f.geo, f.at(0, -10), Destination::parking(0));
        REQUIRE(r.ok);
        CHECK(r.taxiways == std::vector<std::string>{"A", "B", "C"});
        CHECK(lastLegX(r) > 0.0f);
    }
    {
        const Fixture f(squareWithStandOnC(90.0)); // faces east: worth the runway (penalty 300 m)
        auto r = planTaxiRouteTo(f.apt, f.geo, f.at(0, -10), Destination::parking(0));
        REQUIRE(r.ok);
        CHECK(r.taxiways == std::vector<std::string>{"09/27", "C"});
        CHECK(lastLegX(r) < 0.0f);
        CHECK(r.warnings.empty());

        // Without the preference: the short way, against the stand - but not
        // past it and back (no turning on the spot)
        RouteOptions opt;
        opt.arrivalAgainstHeadingCostM = 0.0;
        r = planTaxiRouteTo(f.apt, f.geo, f.at(0, -10), Destination::parking(0), opt);
        REQUIRE(r.ok);
        CHECK(r.taxiways == std::vector<std::string>{"A", "B", "C"});
        const Vec2 stand = f.at(50, 100);
        for (const Vec2 p : r.points) {
            if (std::abs(p.y - stand.y) < 1.0f) { // on C
                CHECK(p.x >= stand.x - 0.5f);
            }
        }
    }
}

TEST_CASE("taxi route: other parking positions are not taxied through", "[route]")
{
    // Destination stand east of C (as squareWithStand); another stand on A
    // (x 50) and - second case - one on the runway too
    auto withStands = [](bool onRunwayToo) {
        std::string text = squareWithStand(false);
        char rows[256];
        std::snprintf(rows, sizeof rows, "1300 0 %.9f 90 tie_down props On A\n%s", 50 * kM,
                      onRunwayToo ? "1300 0.000449661 0 0 tie_down props On RWY\n" : ""); // 50 m north of A
        text.insert(text.find("99\n"), rows);
        return text;
    };
    {
        const Fixture f(withStands(false));
        REQUIRE(f.geo.startups.size() == 2);
        auto r = planTaxiRouteTo(f.apt, f.geo, f.at(0, -10), Destination::parking(0));
        REQUIRE(r.ok);
        CHECK(r.taxiways == std::vector<std::string>{"09/27", "C"}); // around "On A", over the runway
        CHECK(r.warnings.empty());

        RouteOptions opt;
        opt.otherStandCostM = 0.0;
        r = planTaxiRouteTo(f.apt, f.geo, f.at(0, -10), Destination::parking(0), opt);
        REQUIRE(r.ok);
        CHECK(r.taxiways == std::vector<std::string>{"A", "B"}); // straight through it
    }
    {
        const Fixture f(withStands(true)); // both ways blocked: through one, named
        REQUIRE(f.geo.startups.size() == 3);
        const auto r = planTaxiRouteTo(f.apt, f.geo, f.at(0, -10), Destination::parking(0));
        REQUIRE(r.ok);
        REQUIRE(r.warnings.size() == 1);
        CHECK(r.warnings[0].find("Crosses parking position On") != std::string::npos);
        // Starting at a stand: that one does not count
        const auto out = planTaxiRouteTo(f.apt, f.geo, f.at(50, 0), Destination::parking(0));
        REQUIRE(out.ok);
        CHECK(out.taxiways == std::vector<std::string>{"A", "B"});
        CHECK(out.warnings.empty());
    }
}

TEST_CASE("taxi route: a plain yellow line through the stand is its lead-in", "[route]")
{
    // Stand at (60, 50) facing north-west; a single solid yellow line (apt.dat
    // type 2, no guide line) from taxiway B at (100, 20) through it to (20, 80)
    std::string text = square(false);
    char rows[512];
    std::snprintf(rows, sizeof rows,
                  "1300 %.9f %.9f 307 tie_down props Spot\n"
                  "120 row\n111 %.9f %.9f 2\n115 %.9f %.9f\n",
                  50 * kM, 60 * kM, 20 * kM, 100 * kM, 80 * kM, 20 * kM);
    text.insert(text.find("99\n"), rows);
    const Fixture f(text);
    REQUIRE(f.geo.lines.size() == 1);
    CHECK_FALSE(f.geo.lines[0].guide);

    auto r = planTaxiRouteTo(f.apt, f.geo, f.at(0, -10), Destination::parking(0));
    REQUIRE(r.ok);
    // A, B to y 20, along the line (50 m) - not B to y 50 and a 40 m hop across
    CHECK(r.lengthM == Approx(10 + 100 + 20 + 50).margin(1.0));

    RouteOptions opt;
    opt.standLineM = -1.0; // off: the line is not used
    opt.behindStandM = 0.0; // (nor straight behind: the nearest points only)
    r = planTaxiRouteTo(f.apt, f.geo, f.at(0, -10), Destination::parking(0), opt);
    REQUIRE(r.ok);
    CHECK(r.lengthM == Approx(10 + 60 + 50).margin(1.0)); // along A to x 60, a 50 m hop north
}

TEST_CASE("taxi route: a stand without lead-in line is entered from straight behind", "[route]")
{
    // Diagonal taxiway T (0, 0) - (200, 100); stand at (100, 100) facing 297.
    // The nearest point of T is (120, 60), off to the side (hop 333 deg); the
    // ray straight behind the stand (117 deg) meets T at about (150, 75).
    char text[1024];
    std::snprintf(text, sizeof text,
                  "1 0 0 0 XBHD Behind\n"
                  "1302 datum_lat 0\n1302 datum_lon 0\n"
                  "1201 0 0 both 0 A\n"
                  "1201 %.9f %.9f both 1 B\n"
                  "1202 0 1 twoway taxiway_C T\n"
                  "1300 %.9f %.9f 297 tie_down props Spot\n"
                  "99\n",
                  100 * kM, 200 * kM, 100 * kM, 100 * kM);
    const Fixture f(text);
    const auto bearingOfHop = [](const TaxiRoute &r) {
        const Vec2 d = r.points.back() - r.points[r.points.size() - 2];
        return std::fmod(std::atan2(d.x, d.y) * 180.0 / 3.14159265358979 + 360.0, 360.0);
    };
    auto r = planTaxiRouteTo(f.apt, f.geo, f.at(205, 100), Destination::parking(0));
    REQUIRE(r.ok);
    CHECK(bearingOfHop(r) == Approx(297).margin(3.0));

    RouteOptions opt;
    opt.behindStandM = 0.0; // off: only the nearest point
    r = planTaxiRouteTo(f.apt, f.geo, f.at(205, 100), Destination::parking(0), opt);
    REQUIRE(r.ok);
    CHECK(bearingOfHop(r) == Approx(333.4).margin(3.0));
}

TEST_CASE("taxi route: no hairpin over a short piece (two allowed turns)", "[route]")
{
    // A east (-200,0)-(100,0); B 4 m south (100,0)-(100,-4); C back west to
    // (0,-40): 90 + 70 degrees within 4 m. The long way: D, E, F, G around
    // (160,0) - (160,-60) - (0,-60) - north to (0,-40).
    char text[2048];
    std::snprintf(text, sizeof text,
                  "1 0 0 0 XHPN Hairpin\n"
                  "1302 datum_lat 0\n1302 datum_lon 0\n"
                  "1201 0 %.9f both 0\n1201 0 %.9f both 1\n1201 %.9f %.9f both 2\n1201 %.9f 0 both 3\n"
                  "1201 0 %.9f both 4\n1201 %.9f %.9f both 5\n1201 %.9f 0 both 6\n"
                  "1202 0 1 twoway taxiway_C A\n1202 1 2 twoway taxiway_C B\n1202 2 3 twoway taxiway_C C\n"
                  "1202 1 4 twoway taxiway_C D\n1202 4 5 twoway taxiway_C E\n1202 5 6 twoway taxiway_C F\n"
                  "1202 6 3 twoway taxiway_C G\n"
                  "99\n",
                  -200 * kM, 100 * kM, -4 * kM, 100 * kM, -40 * kM, 160 * kM, -60 * kM, 160 * kM, -60 * kM);
    const Fixture f(text);
    auto r = planTaxiRoute(f.apt, f.geo, f.at(-210, 0), f.at(0, -42));
    REQUIRE(r.ok);
    CHECK(std::find(r.taxiways.begin(), r.taxiways.end(), "B") == r.taxiways.end());
    CHECK(std::find(r.taxiways.begin(), r.taxiways.end(), "E") != r.taxiways.end());
    CHECK(r.warnings.empty());

    // Any single turn allowed: still not, as the route would reverse within
    // 35 m (the loop check rules out its sharpest turn and plans again)
    RouteOptions opt;
    opt.maxTurnDeg = 179.0;
    r = planTaxiRoute(f.apt, f.geo, f.at(-210, 0), f.at(0, -42), opt);
    REQUIRE(r.ok);
    CHECK(std::find(r.taxiways.begin(), r.taxiways.end(), "B") == r.taxiways.end());
    CHECK(r.warnings.empty());
}

TEST_CASE("taxi route: a dashed lead-in leads on to the taxiway beyond its last dash", "[route]")
{
    // Stand at (50, 40) facing south, between A (y 0) and C (y 100). Its
    // lead-in: solid from A (y 4) through the stand to y 70, then two dashes
    // (73.5-75.5, 79-80.5); the last one ends 19.5 m short of C and only 5 m
    // from the previous dash. The stand is entered from C, the way it faces -
    // also when every line is drawn twice (as some sceneries do).
    auto airport = [](bool twice) {
        std::string text = square(false);
        auto line = [&](double y0, double y1) {
            char row[256];
            std::snprintf(row, sizeof row, "120 lead\n111 %.9f %.9f 1\n115 %.9f %.9f\n", y0 * kM, 50 * kM, y1 * kM,
                          50 * kM);
            return std::string(row) + (twice ? std::string(row) : std::string());
        };
        char stand[128];
        std::snprintf(stand, sizeof stand, "1300 %.9f %.9f 180 tie_down props Spot\n", 40 * kM, 50 * kM);
        text.insert(text.find("99\n"), stand + line(4, 70) + line(73.5, 75.5) + line(79, 80.5));
        return text;
    };
    for (const bool twice : {false, true}) {
        INFO("lines drawn twice: " << twice);
        const Fixture f(airport(twice));
        const auto r = planTaxiRouteTo(f.apt, f.geo, f.at(0, -10), Destination::parking(0));
        REQUIRE(r.ok);
        CHECK(std::find(r.taxiways.begin(), r.taxiways.end(), "C") != r.taxiways.end());
        // The last stretch runs south (towards -y) onto the stand
        const Vec2 stand = f.at(50, 40);
        std::size_t k = r.points.size() - 1;
        while (k > 0 && length(r.points[k] - stand) < 5.0f) {
            --k;
        }
        CHECK(r.points[k].y - stand.y >= 5.0f);
        CHECK(std::abs(r.points[k].x - stand.x) < 2.0f);
    }
}

TEST_CASE("taxi route: a runway is entered in its takeoff direction if possible", "[route]")
{
    // Runway 09/27 eastwards from (0, 0). Its west end is met by N, coming from
    // the north-east (135 degrees off 09), and by S from the west (14 degrees
    // off). The start is in the north-east; W leads around the end.
    auto airport = [](bool withSouth) {
        char text[2048];
        std::snprintf(text, sizeof text,
                      "1 0 0 0 XRWY Runway\n"
                      "1302 datum_lat 0\n1302 datum_lon 0\n"
                      "100 45 1 0 0.25 0 0 0 09 0 0 0 0 0 0 0 0 27 0 %.9f 0 0 0 0 0 0\n"
                      "1201 0 0 both 0 End\n"
                      "1201 0 %.9f both 1 East\n"
                      "1201 %.9f %.9f both 2 NE\n"
                      "1201 %.9f %.9f both 3 NW\n"
                      "1201 %.9f %.9f both 4 SW\n"
                      "1202 0 1 twoway runway 09/27\n"
                      "1202 2 0 twoway taxiway_C N\n"
                      "%s"
                      "99\n",
                      2000 * kM, 2000 * kM, 200 * kM, 200 * kM, 200 * kM, -400 * kM, -100 * kM, -400 * kM,
                      withSouth ? "1202 2 3 twoway taxiway_C W\n1202 3 4 twoway taxiway_C W\n"
                                  "1202 4 0 twoway taxiway_C S\n"
                                : "");
        return std::string(text);
    };
    {
        const Fixture f(airport(true));
        REQUIRE(f.geo.runways.size() == 1);
        const auto to = findDestination(f.geo, "09");
        auto r = planTaxiRouteTo(f.apt, f.geo, f.at(205, 205), to);
        REQUIRE(r.ok);
        CHECK(r.taxiways == std::vector<std::string>{"W", "S"});
        CHECK(r.warnings.empty());
        CHECK(length(r.points.back() - to.position(f.geo)) < 1.0f);

        // Started in the west: S is the short way anyway
        r = planTaxiRouteTo(f.apt, f.geo, f.at(-405, -105), to);
        REQUIRE(r.ok);
        CHECK(r.taxiways == std::vector<std::string>{"S"});

        // Manual routes: the gap to the runway is filled that way too
        auto m = planManualRoute(f.apt, f.geo, f.at(205, 205), parseManualRoute(f.geo, "W, 09"));
        REQUIRE(m.ok);
        CHECK(m.taxiways == std::vector<std::string>{"W", "S"});
        m = planManualRoute(f.apt, f.geo, f.at(205, 205), parseManualRoute(f.geo, "W, S, 09")); // S: entry on its only piece
        REQUIRE(m.ok);
        CHECK(m.taxiways == std::vector<std::string>{"W", "S"});
        CHECK(m.warnings.empty());
        m = planManualRoute(f.apt, f.geo, f.at(205, 205), parseManualRoute(f.geo, "N, 09")); // N leads in only against it
        REQUIRE(m.ok);
        CHECK(m.taxiways == std::vector<std::string>{"N"});
        REQUIRE(m.warnings.size() == 1);
        CHECK(m.warnings[0].find("RWY 09 against the takeoff direction") != std::string::npos);

        RouteOptions opt;
        opt.maxRunwayEntryDeg = 180.0; // off: the shortest
        r = planTaxiRouteTo(f.apt, f.geo, f.at(205, 205), to, opt);
        REQUIRE(r.ok);
        CHECK(r.taxiways == std::vector<std::string>{"N"});
    }
    {
        const Fixture f(airport(false)); // no other way: taken, with a warning
        const auto r = planTaxiRouteTo(f.apt, f.geo, f.at(205, 205), findDestination(f.geo, "09"));
        REQUIRE(r.ok);
        CHECK(r.taxiways == std::vector<std::string>{"N"});
        REQUIRE(r.warnings.size() == 1);
        CHECK(r.warnings[0].find("RWY 09 against the takeoff direction") != std::string::npos);
    }
}

TEST_CASE("taxi route: no hop back to the end of a runway met a little past it", "[route]")
{
    // Runway 09/27; T joins the centreline at (50, 0), coming from the north-west
    char text[1024];
    std::snprintf(text, sizeof text,
                  "1 0 0 0 XHOP Hop\n"
                  "1302 datum_lat 0\n1302 datum_lon 0\n"
                  "100 45 1 0 0.25 0 0 0 09 0 0 0 0 0 0 0 0 27 0 %.9f 0 0 0 0 0 0\n"
                  "1201 0 %.9f both 0 Join\n"
                  "1201 0 %.9f both 1 East\n"
                  "1201 %.9f %.9f both 2 NW\n"
                  "1202 0 1 twoway runway 09/27\n"
                  "1202 2 0 twoway taxiway_C T\n"
                  "99\n",
                  2000 * kM, 50 * kM, 2000 * kM, 200 * kM, -150 * kM);
    const Fixture f(text);
    const auto r = planTaxiRouteTo(f.apt, f.geo, f.at(-155, 205), findDestination(f.geo, "09"));
    REQUIRE(r.ok);
    CHECK(r.warnings.empty());
    CHECK(length(r.points.back() - f.at(50, 0)) < 1.0f);
}

TEST_CASE("taxi route: on a taxiway the route leaves ahead of the aircraft", "[route]")
{
    // Ring of taxiways A(0,0) B(100,0) C(100,100) D(0,100); an optional stand at (30,5)
    auto ring = [](bool stand) {
        char text[1024];
        std::snprintf(text, sizeof text,
                      "1 0 0 0 XRNG Ring\n"
                      "1302 datum_lat 0\n1302 datum_lon 0\n"
                      "%s"
                      "1201 0 0 both 0 A\n"
                      "1201 0 %.9f both 1 B\n"
                      "1201 %.9f %.9f both 2 C\n"
                      "1201 %.9f 0 both 3 D\n"
                      "1202 0 1 twoway taxiway_C A\n"
                      "1202 1 2 twoway taxiway_C B\n"
                      "1202 2 3 twoway taxiway_C C\n"
                      "1202 3 0 twoway taxiway_C D\n"
                      "99\n",
                      stand ? "1300 0.000045 0.000270 180 gate jets S1\n" : "", 100 * kM, 100 * kM, 100 * kM,
                      100 * kM);
        return std::string(text);
    };
    const Fixture f(ring(false));
    const Vec2 from = f.at(30, 0), to = f.at(110, 50);
    RouteOptions opt;
    SECTION("no heading: shortest, behind or not")
    {
        const auto r = planTaxiRoute(f.apt, f.geo, from, to, opt);
        REQUIRE(r.ok);
        CHECK(r.taxiways == std::vector<std::string>{"A", "B"});
    }
    SECTION("facing east: the short way, it is ahead")
    {
        opt.startHeadingDeg = 90.0;
        const auto r = planTaxiRoute(f.apt, f.geo, from, to, opt);
        REQUIRE(r.ok);
        CHECK(r.taxiways == std::vector<std::string>{"A", "B"});
        CHECK(r.warnings.empty());
    }
    SECTION("facing west: around the ring, not turning back")
    {
        opt.startHeadingDeg = 270.0;
        const auto r = planTaxiRoute(f.apt, f.geo, from, to, opt);
        REQUIRE(r.ok);
        CHECK(r.taxiways == std::vector<std::string>{"A", "D", "C", "B"});
        CHECK(r.lengthM == Approx(30 + 100 + 100 + 50 + 10).margin(1.0));
        CHECK(r.warnings.empty());
        // Manual routes too
        const auto spec = parseManualRoute(f.geo, "B");
        const auto m = planManualRoute(f.apt, f.geo, from, spec, opt);
        REQUIRE(m.ok);
        REQUIRE(m.points.size() >= 3); // up to where it joins B (no destination yet): west first, along A to D
        CHECK(length(m.points[1] - f.at(0, 0)) < 1.0f);
        CHECK(m.lengthM == Approx(30 + 100 + 100).margin(1.0));
    }
    SECTION("facing west, turning back cheaper than the detour: behind (warned)")
    {
        opt.startHeadingDeg = 270.0;
        opt.startTurnBackCostM = 100.0; // detour 160 m longer
        const auto r = planTaxiRoute(f.apt, f.geo, from, to, opt);
        REQUIRE(r.ok);
        CHECK(r.taxiways == std::vector<std::string>{"A", "B"});
        CHECK(r.warnings == std::vector<std::string>{"The route starts behind the aircraft (turn around first)."});
    }
    SECTION("facing north-west, a little beside the taxiway: still ahead")
    {
        opt.startHeadingDeg = 300.0;
        const auto r = planTaxiRoute(f.apt, f.geo, f.at(30, 4), to, opt);
        CHECK(r.taxiways == std::vector<std::string>{"A", "D", "C", "B"});
        CHECK(r.warnings.empty());
    }
    SECTION("at a stand: may be pushed back, the shortest way")
    {
        const Fixture fs(ring(true));
        opt.startHeadingDeg = 270.0;
        const auto r = planTaxiRoute(fs.apt, fs.geo, fs.at(30, 0), fs.at(110, 50), opt);
        REQUIRE(r.ok);
        CHECK(r.taxiways == std::vector<std::string>{"A", "B"});
    }
}

TEST_CASE("taxi route: facing away from the only way, it starts behind (warned)", "[route]")
{
    const Fixture f("1 0 0 0 XLIN Line\n1302 datum_lat 0\n1302 datum_lon 0\n"
                    "1201 0 0 both 0 A\n1201 0 " + std::to_string(200 * kM) + " both 1 B\n"
                    "1202 0 1 twoway taxiway_C A\n99\n");
    RouteOptions opt;
    opt.startHeadingDeg = 270.0;
    const auto r = planTaxiRoute(f.apt, f.geo, f.at(100, 0), f.at(190, 10), opt);
    REQUIRE(r.ok);
    CHECK(r.lengthM == Approx(90 + 10).margin(1.0));
    CHECK(r.warnings == std::vector<std::string>{"The route starts behind the aircraft (turn around first)."});
}
