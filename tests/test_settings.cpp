#include "Settings.h"

#include "TestUtil.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <sstream>

using namespace aptnav;
using Catch::Approx;

TEST_CASE("settings: defaults survive an empty file", "[settings]")
{
    std::istringstream in("");
    CHECK(readSettings(in) == Settings{});

    // Default transparency: background 90 %, surfaces & labels 40 %
    CHECK(Settings{}.backgroundOpacity == Approx(0.1f));
    CHECK(Settings{}.surfaceOpacity == Approx(0.6f));
}

TEST_CASE("settings: write/read round trip", "[settings]")
{
    Settings s;
    s.windowWidth = 812;
    s.windowHeight = 333;
    s.windowLeft = 7;
    s.windowTop = 1200;
    s.moveStep = 50;
    s.snapMargin = 0;
    s.backgroundOpacity = 0.25f;
    s.surfaceOpacity = 0.75f;
    s.viewMode = ViewMode::FollowAircraft;
    s.followMetresPerPixel = 0.5f;
    s.headingUp = true;
    s.layers.taxiNetwork = true;
    s.layers.startupLabels = false;
    s.layers.boundary = false;

    std::stringstream io;
    writeSettings(io, s);
    CHECK(readSettings(io) == s);
}

TEST_CASE("settings: unknown keys, junk and invalid values are ignored", "[settings]")
{
    std::istringstream in("# comment\n"
                          "; other comment\n"
                          "no equals sign\n"
                          "unknown_key = 5\n"
                          "window_width = abc\n"
                          "window_height = 12x\n"
                          "move_step =   250  \r\n"
                          "heading_up = maybe\n"
                          "layer_lines = off\n"
                          "view_mode = sideways\n"
                          "surface_opacity = 0.5\n");
    const Settings s = readSettings(in);
    const Settings d;
    CHECK(s.windowWidth == d.windowWidth);
    CHECK(s.windowHeight == d.windowHeight);
    CHECK(s.moveStep == 250);
    CHECK(s.headingUp == d.headingUp);
    CHECK_FALSE(s.layers.lines);
    CHECK(s.viewMode == d.viewMode);
    CHECK(s.surfaceOpacity == Approx(0.5f));
}

TEST_CASE("settings: values are clamped", "[settings]")
{
    std::istringstream in("window_width = 5\nwindow_height = 99999\nbackground_opacity = 3\n"
                          "surface_opacity = -1\nmove_step = 0\nfollow_metres_per_pixel = 1000\n");
    const Settings s = readSettings(in);
    CHECK(s.windowWidth == 200);
    CHECK(s.windowHeight == 4000);
    CHECK(s.backgroundOpacity == Approx(1.0f));
    CHECK(s.surfaceOpacity == Approx(0.0f));
    CHECK(s.moveStep == 1);
    CHECK(s.followMetresPerPixel == Approx(20.0f));
}

TEST_CASE("settings: file save and load", "[settings]")
{
    aptnav::test::TempRoot root;
    const auto file = root.path / "AptNavNG.ini";

    Settings s;
    CHECK_FALSE(loadSettings(file, s));   // missing file: unchanged
    CHECK(s == Settings{});

    s.windowWidth = 777;
    s.layers.runways = false;
    REQUIRE(saveSettings(file, s));
    CHECK_FALSE(std::filesystem::exists(root.path / "AptNavNG.ini.tmp"));

    Settings loaded;
    REQUIRE(loadSettings(file, loaded));
    CHECK(loaded == s);

    CHECK_FALSE(saveSettings(root.path / "no" / "such" / "dir" / "x.ini", s));
}
